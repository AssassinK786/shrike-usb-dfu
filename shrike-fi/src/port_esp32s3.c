// SPDX-License-Identifier: MIT OR Apache-2.0
// slg_port_t for the Shrike-Fi (ESP32-S3) and the glue that loads the FPGA.
// Load sequence: the common one in slg47910.c (PWR/EN reset 300 ms, Renesas Fig. 26 CONFIG handshake, pure GPIO bit-bang,
// CONFIG pad without pull-up). This file only provides the pin operations; uart_bridge_link(false) wraps the load.
// After the load SS/SCK/MOSI/CONFIG are released as floating inputs (the running design may drive them).
// -DSLG_LEGACY_LOAD keeps the old SPI2 sequence for comparison (starts a design only on the first load after power-up).
#include <string.h>
#include <stdio.h>
#include "soc/gpio_reg.h"
#include "soc/io_mux_reg.h"
#include "soc/gpio_struct.h"
#include "board.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_rom_sys.h"
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fpga.h"
#include "slg47910.h"
#include "uart_bridge.h"
#include "hal/gpio_ll.h"
#include "esp_cpu.h"
#include "esp_log.h"
#include "esp_timer.h"
#ifndef BITBANG
#define BITBANG 0   // 1: plain-GPIO bit-bang like DiscoBSD /dev/fpga (no SPI peripheral); 0: SPI2 host
#endif
#ifndef BB_HALF_CYC
#define BB_HALF_CYC 120   // CPU cycles per half clock period (240 MHz: 0.5 us -> ~1 MHz)
#endif

static bool configured;
volatile uint32_t fpga_config_count;
#ifdef SLG_LEGACY_LOAD
static spi_device_handle_t dev;
#endif

static void out(int pin, bool v)
{
    gpio_set_level(pin, v);                       // latch first, no glitch
    gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT);
}

// ---- common load sequence (slg47910.c): pure GPIO bit-bang, CONFIG (MISO pad, S3 GPIO13) a plain input without pull ----
static uint32_t claimed;   // SS/SCK/MOSI pins taken over as plain GPIO outputs
static void bb_drive(slg_pin_t pin, bool v)
{
    int g;
    switch (pin) {
    case SLG_PIN_SS: g = BOARD_SPI_SS_PIN; break;
    case SLG_PIN_SCK: g = BOARD_SPI_SCK_PIN; break;
    case SLG_PIN_MOSI: g = BOARD_SPI_MOSI_PIN; break;
    case SLG_PIN_EN: out(BOARD_FPGA_EN_PIN, v); return;
    default: out(BOARD_FPGA_PWR_PIN, v); return;
    }
    if (!(claimed & (1u << g))) {   // first time: drop UART/SPI routing, then drive as GPIO
        gpio_reset_pin(g);
        gpio_set_level(g, v);
        esp_rom_gpio_connect_out_signal(g, SIG_GPIO_OUT_IDX, false, false);
        gpio_set_direction(g, GPIO_MODE_INPUT_OUTPUT);
        claimed |= 1u << g;
    } else {
        gpio_set_level(g, v);
    }
}
static void float_in(int pin)
{
    gpio_reset_pin(pin); gpio_set_direction(pin, GPIO_MODE_INPUT); gpio_set_pull_mode(pin, GPIO_FLOATING);
}
static void bb_config_input(void) { float_in(BOARD_SPI_MISO_PIN); }   // no pull-up: it made the reset fail
static bool bb_config_level(void) { return gpio_get_level(BOARD_SPI_MISO_PIN); }
static inline void bb_wait(uint32_t cyc) { uint32_t t0 = esp_cpu_get_cycle_count(); while ((uint32_t)(esp_cpu_get_cycle_count() - t0) < cyc) {} }
static void bb_clock_bit(bool mosi)   // ~1 MHz
{
    gpio_ll_set_level(&GPIO, BOARD_SPI_MOSI_PIN, mosi);
    bb_wait(BB_HALF_CYC);
    gpio_ll_set_level(&GPIO, BOARD_SPI_SCK_PIN, 1);
    bb_wait(BB_HALF_CYC);
    gpio_ll_set_level(&GPIO, BOARD_SPI_SCK_PIN, 0);
}
static void bb_release(void)
{
    float_in(BOARD_SPI_SS_PIN); float_in(BOARD_SPI_SCK_PIN); float_in(BOARD_SPI_MOSI_PIN); float_in(BOARD_SPI_MISO_PIN);
    claimed = 0;
}
static void bb_delay_us(uint32_t us)   // short waits busy, long ones yield (tick 10 ms)
{
    if (us > 20000) vTaskDelay(pdMS_TO_TICKS(us / 1000) + 1); else esp_rom_delay_us(us);
}
static uint32_t bb_now_us(void) { return (uint32_t)esp_timer_get_time(); }
static const slg_bb_port_t bb_port = {bb_drive, bb_config_input, bb_config_level, bb_clock_bit, bb_release, bb_delay_us, bb_now_us};

#ifdef SLG_LEGACY_LOAD
static void set_pins(bool en, bool pwr, bool ss)
{
    out(BOARD_SPI_SS_PIN, ss);
    out(BOARD_FPGA_EN_PIN, en);
    out(BOARD_FPGA_PWR_PIN, pwr);
}
static void delay_us(uint32_t us)
{
    if (us >= 2000) vTaskDelay((pdMS_TO_TICKS((us + 999) / 1000) ?: 0) + 1); else esp_rom_delay_us(us);  // round UP to whole ticks (100 Hz: 2..9 ms would round to 0)
}
static void lg_drive(int pin, int lv)
{
    gpio_set_level(pin, lv);
    esp_rom_gpio_connect_out_signal(pin, SIG_GPIO_OUT_IDX, false, false);
    gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT);
}
static inline void lg_wait(uint32_t cyc) { uint32_t t0 = esp_cpu_get_cycle_count(); while ((uint32_t)(esp_cpu_get_cycle_count() - t0) < cyc) {} }
static bool spi_begin(void)
{
#if BITBANG
    lg_drive(BOARD_SPI_SCK_PIN, 0); lg_drive(BOARD_SPI_MOSI_PIN, 0);
    gpio_reset_pin(BOARD_SPI_MISO_PIN); gpio_set_direction(BOARD_SPI_MISO_PIN, GPIO_MODE_INPUT);
    esp_rom_delay_us(1000);
    return true;
#endif
    spi_bus_config_t bus = {.mosi_io_num = BOARD_SPI_MOSI_PIN, .miso_io_num = BOARD_SPI_MISO_PIN,
                            .sclk_io_num = BOARD_SPI_SCK_PIN, .quadwp_io_num = -1, .quadhd_io_num = -1,
                            .max_transfer_sz = 4092};
    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;
    spi_device_interface_config_t d = {.clock_speed_hz = SLG_SPI_HZ, .mode = 0, .spics_io_num = -1, .queue_size = 1};
    if (spi_bus_add_device(SPI2_HOST, &d, &dev) != ESP_OK) { spi_bus_free(SPI2_HOST); return false; }
    esp_rom_delay_us(1000);   // DiscoBSD fpga.c:92: 1 ms between SS low and the first clock
    return true;
}
#ifndef XCLK_BITS
#define XCLK_BITS 0     // extra SCK cycles (MOSI=0, SS still low) after the last bitstream byte; 0 = none
#endif
static bool spi_write(const uint8_t *data, size_t n)
{
#if BITBANG
    for (size_t i = 0; i < n; i++) {
        uint8_t b = data[i];
        for (int k = 7; k >= 0; k--) {
            gpio_ll_set_level(&GPIO, BOARD_SPI_MOSI_PIN, (b >> k) & 1);
            lg_wait(BB_HALF_CYC);
            gpio_ll_set_level(&GPIO, BOARD_SPI_SCK_PIN, 1);
            lg_wait(BB_HALF_CYC);
            gpio_ll_set_level(&GPIO, BOARD_SPI_SCK_PIN, 0);
        }
    }
    esp_rom_delay_us(1000);
    return true;
#endif
    bool img = (n == SLG_IMAGE_SIZE);
    while (n) {
        size_t k = n > 4092 ? 4092 : n;
        spi_transaction_t t = {.length = k * 8, .tx_buffer = data};
        if (spi_device_transmit(dev, &t) != ESP_OK) return false;
        data += k; n -= k;
    }
    esp_rom_delay_us(1000);   // DiscoBSD fpga.c:123: 1 ms after the last byte with SS still low (the loader raises SS next)
#if XCLK_BITS > 0
    if (img) {   // extra clocks after the last byte, SS low (the loader raises SS right after spi_write returns)
        static const uint8_t z[(XCLK_BITS + 7) / 8];
        spi_transaction_t t = {.length = XCLK_BITS, .tx_buffer = z};
        if (spi_device_transmit(dev, &t) != ESP_OK) return false;
    }
#endif
    return true;
}
static void spi_end(void)
{
#if !BITBANG
    spi_bus_remove_device(dev);
    spi_bus_free(SPI2_HOST);
#endif
    // DiscoBSD end state: pins stay DRIVEN as plain GPIO (SS=1, SCK=0, MOSI=0), never released; MISO input.
    const int o[] = {BOARD_SPI_SS_PIN, BOARD_SPI_SCK_PIN, BOARD_SPI_MOSI_PIN};
    const int lv[] = {1, 0, 0};
    for (unsigned i = 0; i < 3; i++) {
        gpio_set_level(o[i], lv[i]);
        esp_rom_gpio_connect_out_signal(o[i], SIG_GPIO_OUT_IDX, false, false);
        gpio_set_direction(o[i], GPIO_MODE_INPUT_OUTPUT);
    }
    gpio_reset_pin(BOARD_SPI_MISO_PIN); gpio_set_direction(BOARD_SPI_MISO_PIN, GPIO_MODE_INPUT); gpio_set_pull_mode(BOARD_SPI_MISO_PIN, GPIO_FLOATING);
}
static const slg_port_t port = {set_pins, delay_us, spi_begin, spi_write, spi_end, &bb_port};
#else
static const slg_port_t port = {NULL, NULL, NULL, NULL, NULL, &bb_port};
#endif

void fpga_init(void)
{
    out(BOARD_FPGA_EN_PIN, 0);
    out(BOARD_FPGA_PWR_PIN, 0);
    configured = false;
}
bool fpga_configure(const uint8_t *img)
{
    uart_bridge_link(false);  // pins back to inputs before the loader takes them
    configured = slg_configure(&port, img, SLG_IMAGE_SIZE);
    const slg_info_t *i = slg_last_info();
    ESP_LOGI("fpga", "load %s: CONFIG LOW after %d us, extra clocks %d, CONFIG %s%s", configured ? "ok" : "FAILED",
             i->config_low_us, i->extra_clocks, i->config_high ? "HIGH" : "LOW",
             i->err == SLG_E_CONFIG_NEVER_LOW ? " (never LOW: chip not reset)" : i->err == SLG_E_CONFIG_NEVER_HIGH ? " (never HIGH)" : "");
    uart_bridge_link(configured);
    fpga_config_count++;
    return configured;
}
bool fpga_is_configured(void) { return configured; }
