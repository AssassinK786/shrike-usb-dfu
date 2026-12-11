// SPDX-License-Identifier: MIT OR Apache-2.0
// shrike-usb-dfu: USB DFU + two FPGA serial ports for the Shrike Lite.
// Boot: configure the FPGA from the image in flash (if any), then serve USB.
#include "board.h"
#include "dfu.h"
#include "fpga.h"
#include "hardware/gpio.h"
#include "hardware/watchdog.h"
#include "pico/bootrom.h"
#include "pico/time.h"
#include "store.h"
#include "tusb.h"
#include "uart_bridge.h"
#include <string.h>

#ifdef PIN_PROBE  // bench only: once a second, CDC0 gets the number of edges seen on GPIO0..15 in 20000 samples
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include <stdio.h>
volatile unsigned pp_spi, pp_xr;  // pp_spi (CDC0 baud 8300 = data high, 8301 = data low): speak the vendor gpio_extender_14pin SPI protocol each probe round
static void ext14(unsigned mode)
{
    unsigned hi = mode == 1 || mode == 4;
    spi_init(spi0, 500000); spi_set_format(spi0, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(2, GPIO_FUNC_SPI); gpio_set_function(3, GPIO_FUNC_SPI); gpio_set_function(0, GPIO_FUNC_SPI);
    gpio_init(1); gpio_put(1, 1); gpio_set_dir(1, GPIO_OUT);
    const uint8_t all = mode >= 3;  // modes 3/4: all 14 pins outputs, data low/high
    const uint8_t cmds[4][2] = {{0x10, all ? 0x00 : 0xFE}, {0x11, all ? 0x00 : 0x0F}, {0x20, all ? (hi ? 0xFF : 0) : (uint8_t)(hi ? 1 : 0)}, {0x21, all ? (hi ? 0x3F : 0) : (uint8_t)hi}};  // pin 0 (GPIO0, west pad) and pins 12,13 (GPIO17,18) outputs
    for (int k = 0; k < 4; k++) { gpio_put(1, 0); sleep_us(5); spi_write_blocking(spi0, cmds[k], 2); sleep_us(5); gpio_put(1, 1); sleep_us(30); }
    uint8_t rd[2] = {0, 0}, z[2] = {0, 0};
    gpio_put(1, 0); sleep_us(20); spi_write_read_blocking(spi0, z, rd, 1); sleep_us(20); spi_write_read_blocking(spi0, z, rd + 1, 1); sleep_us(20); gpio_put(1, 1);
    pp_xr = (rd[0] << 8) | rd[1];
    spi_deinit(spi0); gpio_init(0); gpio_init(1); gpio_init(2); gpio_init(3);
}
volatile unsigned pp_drive, pp_mode;  // pp_mode 0 square wave, 1 static low, 2 static high
  // CDC0 opened at 8000+n: the probe also drives RP GPIO n (n=14/15) with a square wave (input-direction test)
static void probe_task(void)
{
    static absolute_time_t next;
    if (!tud_cdc_n_connected(0) || !time_reached(next)) return;
    next = make_timeout_time_ms(1000);
    // three phases on GPIO14/15: pull-down, pull-up, none. Per phase: edges/high% of GPIO1, 14, 15.
    char line[360]; int n = 0;
    if (pp_spi) { ext14(pp_spi); sleep_ms(2); }
    n += snprintf(line + n, sizeof line - n, "C%u D%u/%u X%u:%04x ", (unsigned)fpga_config_count, pp_drive, pp_mode, pp_spi, pp_xr);
    for (int ph = 0; ph < 3; ph++) {
        for (unsigned p = 14; p <= 15; p++) {
            if (p == pp_drive) { gpio_init(p); gpio_put(p, pp_mode == 2); gpio_set_dir(p, GPIO_OUT); continue; }
            gpio_init(p); gpio_set_dir(p, GPIO_IN);
            if (ph == 0) gpio_pull_down(p); else if (ph == 1) gpio_pull_up(p); else gpio_disable_pulls(p);
        }
        sleep_us(200);
        unsigned edges[16] = {0}, highs[16] = {0};
        uint32_t prev = gpio_get_all();
        for (int i = 0; i < 20000; i++) {
            if (pp_drive && pp_mode == 0 && (i & 15) == 0) gpio_xor_mask(1u << pp_drive);
            uint32_t v = gpio_get_all();
            uint32_t d = v ^ prev;
            for (int p = 1; p < 16; p++) { edges[p] += (d >> p) & 1; highs[p] += (v >> p) & 1; }
            prev = v;
        }
        n += snprintf(line + n, sizeof line - n, "%s g1:%u/%u g14:%u/%u g15:%u/%u g2:%u g3:%u |", ph == 0 ? "PD" : ph == 1 ? "PU" : "NP",
                      edges[1], highs[1] / 200, edges[14], highs[14] / 200, edges[15], highs[15] / 200, edges[2], edges[3]);
    }
    n += snprintf(line + n, sizeof line - n, "\r\n");
    tud_cdc_n_write(0, line, n);
    tud_cdc_n_write_flush(0);
}
#endif

#ifdef COUNTER_PROBE  // bench only: start-rate test. After each configure, watch GPIO2,1,3,0 (the vendor counter_4bit /
// fpga/cnt4 outputs) for 4 s, nonblocking, and report "R <count> <changes> <distinct values>" on CDC0 while it is open.
#include <stdio.h>
static char cp_line[40];
static bool cp_ready;
static void counter_probe_task(void)
{
    static uint32_t seen_cfg;
    static int state;  // 0 idle, 1 reset low, 2 sampling
    static absolute_time_t t_end;
    static unsigned changes, distinct, prev;
    if (state == 0 && seen_cfg != fpga_config_count) {
        seen_cfg = fpga_config_count;
#ifndef CP_NO_NRESET  // (CP_NO_NRESET: leave GPIO14/15 alone, they are the CDC1 UART)
        gpio_init(14); gpio_init(15);                      // FPGA nreset / up_down (vendor example), driven like the vendor script
        gpio_put(14, 0); gpio_set_dir(14, GPIO_OUT); gpio_put(15, 1); gpio_set_dir(15, GPIO_OUT);
#endif
        t_end = make_timeout_time_ms(200); state = 1; cp_ready = false;
    } else if (state == 1 && time_reached(t_end)) {
#ifndef CP_NO_NRESET
        gpio_put(14, 1);
#endif
        static const unsigned pin[4] = {2, 1, 3, 0};
        for (int i = 0; i < 4; i++) { gpio_set_dir(pin[i], GPIO_IN); }
        changes = 0; distinct = 0; prev = 0xffff;
        t_end = make_timeout_time_ms(4000); state = 2;
    } else if (state == 2) {
        uint32_t g = gpio_get_all();
        unsigned v = ((g >> 2) & 1) | (((g >> 1) & 1) << 1) | (((g >> 3) & 1) << 2) | ((g & 1) << 3);
        if (v != prev) { changes++; prev = v; distinct |= 1u << v; }
        if (time_reached(t_end)) {
            snprintf(cp_line, sizeof cp_line, "R %u %u %u\r\n", (unsigned)seen_cfg, changes, (unsigned)__builtin_popcount(distinct));
            cp_ready = true; state = 0;
        }
    }
    static absolute_time_t next_print;
    if (cp_ready && tud_cdc_n_connected(0) && time_reached(next_print)) {  // repeat once a second while the port is open
        next_print = make_timeout_time_ms(500);
        tud_cdc_n_write(0, cp_line, strlen(cp_line)); tud_cdc_n_write_flush(0);
    }
}
#endif

static void led_task(void)
{
    static absolute_time_t next;
    static bool on;
    if (dfu_busy()) { gpio_put(BOARD_LED_PIN, 1); return; }
    if (dfu_failed()) {  // three short flashes, then a pause (adapted from the pico2-ice status LED's red = failed download)
        uint32_t t = (to_ms_since_boot(get_absolute_time()) % 1500);
        gpio_put(BOARD_LED_PIN, t < 450 && (t % 150) < 75);
        return;
    }
    if (!time_reached(next)) return;
    on = !on;
    gpio_put(BOARD_LED_PIN, on);
    next = make_timeout_time_ms(fpga_is_configured() ? 500 : 100);
}

// Recovery without a button (BOOT_FALLBACK): the watchdog runs from the start and is fed
// while USB is enumerated (or in the first 5 s). scratch[0] says "this run has not enumerated
// yet"; a watchdog reset with it set means USB never came up, so go to BOOTSEL.
#define SCRATCH_ARMED 0x5348524Bu  // "SHRK"
static void watchdog_task(bool *healthy)
{
#ifdef BOOT_FALLBACK
    if (tud_mounted() && !*healthy) { *healthy = true; watchdog_hw->scratch[0] = 0; }
    if (*healthy || to_ms_since_boot(get_absolute_time()) < 5000) watchdog_update();
#else
    (void)healthy;
#endif
}

int main(void)
{
#ifdef BOOT_FALLBACK
    if (watchdog_caused_reboot() && watchdog_hw->scratch[0] == SCRATCH_ARMED) {
        watchdog_hw->scratch[0] = 0;
        reset_usb_boot(0, 0);
    }
    watchdog_hw->scratch[0] = SCRATCH_ARMED;
    watchdog_enable(7000, true);
#endif
    bool healthy = false;
    gpio_init(BOARD_LED_PIN);
    gpio_set_dir(BOARD_LED_PIN, GPIO_OUT);
    fpga_init();
    uart_bridge_init();
    dfu_init();
    const uint8_t *img = store_get();
    if (img) fpga_configure(img);
    const tusb_rhport_init_t usb_device = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
    tusb_init(0, &usb_device);
    for (;;) {
        tud_task();
        uart_bridge_task();
        dfu_task();
        led_task();
#ifdef PIN_PROBE
        probe_task();
#endif
#ifdef COUNTER_PROBE
        counter_probe_task();
#endif
        watchdog_task(&healthy);
    }
}
