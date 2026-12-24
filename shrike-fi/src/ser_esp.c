// SPDX-License-Identifier: MIT OR Apache-2.0
// Serial (CH9102) loader build: protocol on UART0 (GPIO43 TX / GPIO44 RX). Build flag -DSERIAL_DFU=1 (env shrike_fi_ser).
// Boot: configure the FPGA from the stored image, print one log line, silence the ESP log, then serve frames.
#ifdef SERIAL_DFU
#include <string.h>
#include "board.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"
#include "fpga.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ser_core.h"
#include "store.h"

#define PORT UART_NUM_0
extern int store_erase(void);
static const char *TAG = "shrike-fi-ser";
static uint8_t image[SLG_IMAGE_SIZE];

void uart_bridge_link(bool active) { (void)active; }   // stub: the USB-CDC bridges are not part of this build

static void tx(const uint8_t *d, size_t n) { uart_write_bytes(PORT, d, n); }
static void set_baud(uint32_t b) { uart_wait_tx_done(PORT, pdMS_TO_TICKS(500)); uart_set_baudrate(PORT, b); uart_flush_input(PORT); }
static void drive0(int pin)   // DiscoBSD fp_pin()+LO(): level first, force plain-GPIO output signal, then output mode; no reset_pin, no pulls
{
    gpio_set_level(pin, 0);
    esp_rom_gpio_connect_out_signal(pin, SIG_GPIO_OUT_IDX, false, false);
    gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT);
}
static void power_off(uint32_t ms)   // DiscoBSD order: SS, SCK, MOSI driven low BEFORE EN/PWR fall; kept driven through off-time and power-up
{
    drive0(BOARD_SPI_SS_PIN); drive0(BOARD_SPI_SCK_PIN); drive0(BOARD_SPI_MOSI_PIN);
    fpga_init();   // EN, PWR low
    vTaskDelay(pdMS_TO_TICKS(ms));
}
static int sput(const uint8_t *i, size_t n) { return store_put(i, n); }
// Functional probe for the register-file test design (H2 protocol). SPI timing/sampling follows the working DiscoBSD
// /dev/fpgaspi driver (a DiscoBSD ESP32-S3 driver; timing re-implemented here, no code copied): mode 0, MSB first, SS active low, SS low >= ~25 us
// before the first clock, MISO sampled ~0.5 us after the rising edge just before SCLK falls, ~1 MHz. Frames are 2 bytes:
// {0x80|reg, data} writes, {reg, 0} reads (reply byte 1 = reg value; reply byte 0 = previous command ^ 0xA5).
static inline void dly(void) { esp_rom_delay_us(1); }
static void spi_frame(const uint8_t *o, uint8_t *in, int n)
{
    gpio_set_level(BOARD_SPI_SS_PIN, 0); esp_rom_delay_us(25);
    for (int i = 0; i < n; i++) {
        uint8_t v = 0;
        for (int b = 7; b >= 0; b--) {
            gpio_set_level(BOARD_SPI_MOSI_PIN, (o[i] >> b) & 1);
            dly(); gpio_set_level(BOARD_SPI_SCK_PIN, 1); dly();
            v = v << 1 | gpio_get_level(BOARD_SPI_MISO_PIN);
            gpio_set_level(BOARD_SPI_SCK_PIN, 0); dly();
        }
        in[i] = v;
    }
    esp_rom_delay_us(25); gpio_set_level(BOARD_SPI_SS_PIN, 1); esp_rom_delay_us(25);
}
static int probe(uint8_t *raw)
{
    const int pins[] = {BOARD_SPI_SCK_PIN, BOARD_SPI_SS_PIN, BOARD_SPI_MOSI_PIN, BOARD_SPI_MISO_PIN};
    for (unsigned i = 0; i < 4; i++) { gpio_reset_pin(pins[i]); }
    // like DiscoBSD fp_pin(): force the simple-GPIO output signal (func_out_sel 0x100), the SPI master matrix routing may linger
    for (unsigned i = 0; i < 3; i++) esp_rom_gpio_connect_out_signal(pins[i], SIG_GPIO_OUT_IDX, false, false);
    gpio_set_level(BOARD_SPI_SCK_PIN, 0); gpio_set_level(BOARD_SPI_SS_PIN, 1); gpio_set_level(BOARD_SPI_MOSI_PIN, 0);
    gpio_set_direction(BOARD_SPI_SCK_PIN, GPIO_MODE_INPUT_OUTPUT); gpio_set_direction(BOARD_SPI_SS_PIN, GPIO_MODE_INPUT_OUTPUT);
    gpio_set_direction(BOARD_SPI_MOSI_PIN, GPIO_MODE_INPUT_OUTPUT); gpio_set_direction(BOARD_SPI_MISO_PIN, GPIO_MODE_INPUT);
    static const uint8_t pats[16] = {0xA5, 0x5A, 0xFF, 0x00, 0x01, 0x80, 0x3C, 0xC3, 0x5A, 0xA5, 0x00, 0xFF, 0xFE, 0x7F, 0xC3, 0x3C};
    uint8_t t[2], r[2], last = 0; int ok = 0;
    t[0] = 0x00; t[1] = 0; spi_frame(t, r, 2);   // dummy read: sync the design's previous-command byte
    for (int k = 0; k < 16; k++) {
        t[0] = 0x80; t[1] = pats[k]; spi_frame(t, r, 2);
        t[0] = 0x00; t[1] = 0; spi_frame(t, r, 2);
        last = r[1]; ok += last == pats[k];
    }
    *raw = last;
    for (unsigned i = 0; i < 4; i++) { gpio_reset_pin(pins[i]); gpio_set_direction(pins[i], GPIO_MODE_INPUT); gpio_set_pull_mode(pins[i], GPIO_FLOATING); }
    return ok == 16;
}
static const ser_ops_t ops = {tx, set_baud, power_off, fpga_configure, sput, store_get, store_erase, fpga_is_configured,
                              SLG_IMAGE_SIZE, "fi-ser 1.1", probe};

static uint32_t ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

void app_main(void)
{
    gpio_reset_pin(BOARD_LED_PIN); gpio_set_direction(BOARD_LED_PIN, GPIO_MODE_OUTPUT);
    fpga_init();
    const uint8_t *s = store_get();
    bool boot_ok = false, boot_try = s != NULL;
    if (s) { boot_ok = fpga_configure(s); ESP_LOGI(TAG, "stored image: configure -> %d", boot_ok); }
    ESP_LOGI(TAG, "serial loader ready, proto %d", SER_PROTO_VERSION);
    vTaskDelay(pdMS_TO_TICKS(50));            // let the console FIFO drain
    esp_log_level_set("*", ESP_LOG_NONE);     // frames only from here on
    uart_config_t c = {.baud_rate = SER_BAUD_DEFAULT, .data_bits = UART_DATA_8_BITS, .parity = UART_PARITY_DISABLE,
                       .stop_bits = UART_STOP_BITS_1, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT};
    ESP_ERROR_CHECK(uart_driver_install(PORT, 4096, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(PORT, &c));
    ser_init(&ops, image);
    if (boot_try) ser_note_boot(boot_ok);
    uint8_t buf[256];
    uint32_t blink = 0;
    for (;;) {
        int n = uart_read_bytes(PORT, buf, sizeof buf, pdMS_TO_TICKS(10));
        uint32_t t = ms();
        if (n > 0) ser_feed(buf, n, t);
        ser_tick(t);
        if (t - blink > (fpga_is_configured() ? 500u : 100u)) { blink = t; static int led_on; led_on = !led_on; gpio_set_level(BOARD_LED_PIN, led_on); }
    }
}
#endif
