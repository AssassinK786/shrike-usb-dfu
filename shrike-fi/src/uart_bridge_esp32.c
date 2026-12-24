#ifndef SERIAL_DFU  // serial build: no USB, see ser_esp.c for the stub
// SPDX-License-Identifier: MIT OR Apache-2.0
// CDC0 <-> S3 UART1, CDC1 <-> S3 UART2 (GPIO matrix). Behaviour follows shrike-usb-dfu/src/uart_bridge.c (Lite;
// structure adapted from zapta/pico2-ice-usb-dfu, MIT OR Apache-2.0): the pads are plain inputs unless the FPGA is
// configured AND the host has the port open (DTR); line coding comes from the host; a 1200-baud setting on either
// port reboots into the ROM download mode (the Lite: BOOTSEL).
// Untested on the board.
#include <stdint.h>
#include "board.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "soc/rtc_cntl_reg.h"
#include "soc/soc.h"
#include "tinyusb.h"
#include "tinyusb_cdc_acm.h"
#include "tusb.h"
#include "uart_bridge.h"

#define DEFAULT_BAUD 115200
#define BOOTLOADER_MAGIC_BAUD 1200
#define UART_RX_RING 4096
#define UART_TX_RING 2048
#define PUMP_PERIOD_MS 2

static const char *TAG = "uart_bridge";
static const uart_port_t uart_num[UART_BRIDGE_COUNT] = {UART_NUM_1, UART_NUM_2};
static const int tx_pin[UART_BRIDGE_COUNT] = {BOARD_UART0_TX_PIN, BOARD_UART1_TX_PIN};
static const int rx_pin[UART_BRIDGE_COUNT] = {BOARD_UART0_RX_PIN, BOARD_UART1_RX_PIN};
static bool dtr[UART_BRIDGE_COUNT], active[UART_BRIDGE_COUNT], configured;
static volatile bool download_request;
static SemaphoreHandle_t lock;

static void pin_release(int pin)
{
    if (pin < 0) return;
    gpio_reset_pin(pin);  // detaches the peripheral signal, output off
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    gpio_set_pull_mode(pin, GPIO_FLOATING);
}

// Pins are driven only while active; otherwise plain inputs (the pads may be FPGA outputs). Caller holds the lock.
static void apply(int i)
{
    bool want = configured && dtr[i];
    if (want == active[i]) return;
    active[i] = want;
    if (want) {
        uart_flush_input(uart_num[i]);
        uart_set_pin(uart_num[i], tx_pin[i] < 0 ? UART_PIN_NO_CHANGE : tx_pin[i],
                     rx_pin[i] < 0 ? UART_PIN_NO_CHANGE : rx_pin[i], UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        if (rx_pin[i] >= 0) gpio_set_pull_mode(rx_pin[i], GPIO_PULLUP_ONLY);
    } else {
        pin_release(tx_pin[i]);
        pin_release(rx_pin[i]);
    }
}

void uart_bridge_link(bool c)
{
    if (!lock) { configured = c; return; }  // before init
    xSemaphoreTake(lock, portMAX_DELAY);
    configured = c;
    for (int i = 0; i < UART_BRIDGE_COUNT; i++) apply(i);
    xSemaphoreGive(lock);
}

// --- CDC callbacks (TinyUSB task) ---
static void on_line_state(int itf, cdcacm_event_t *ev)
{
    if (itf < 0 || itf >= UART_BRIDGE_COUNT || !lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    dtr[itf] = ev->line_state_changed_data.dtr;
    apply(itf);
    xSemaphoreGive(lock);
}

static void on_line_coding(int itf, cdcacm_event_t *ev)
{
    if (itf < 0 || itf >= UART_BRIDGE_COUNT) return;
    const cdc_line_coding_t *lc = ev->line_coding_changed_data.p_line_coding;
    if (lc->bit_rate == BOOTLOADER_MAGIC_BAUD) { download_request = true; return; }  // handled by the pump task
    uart_port_t u = uart_num[itf];
    uart_set_baudrate(u, lc->bit_rate);
    uart_word_length_t bits = lc->data_bits == 5 ? UART_DATA_5_BITS : lc->data_bits == 6 ? UART_DATA_6_BITS
                            : lc->data_bits == 7 ? UART_DATA_7_BITS : UART_DATA_8_BITS;
    uart_set_word_length(u, bits);
    uart_set_stop_bits(u, lc->stop_bits == CDC_LINE_CODING_STOP_BITS_2 ? UART_STOP_BITS_2 : UART_STOP_BITS_1);
    uart_set_parity(u, lc->parity == CDC_LINE_CODING_PARITY_ODD  ? UART_PARITY_ODD
                     : lc->parity == CDC_LINE_CODING_PARITY_EVEN ? UART_PARITY_EVEN : UART_PARITY_DISABLE);
}

// Reboot into the ROM download mode (S3: USB-Serial/JTAG 303A:1001 on GPIO19/20). UNTESTED on the board.
// RTC_CNTL_OPTION1 FORCE_DOWNLOAD_BOOT survives the software system reset; the ROM checks it and enters download mode.
static void enter_download_mode(void)
{
    ESP_LOGW(TAG, "1200 baud: rebooting to ROM download mode");
    for (int i = 0; i < UART_BRIDGE_COUNT; i++) { pin_release(tx_pin[i]); pin_release(rx_pin[i]); }
    tud_disconnect();                      // host sees the device leave
    vTaskDelay(pdMS_TO_TICKS(100));
    REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
    esp_restart();
}

// --- data path ---
static void usb_to_uart(int i)
{
    uint8_t buf[64];
    for (;;) {
        size_t room = 0, n = 0;
        if (active[i]) {
            if (uart_get_tx_buffer_free_size(uart_num[i], &room) != ESP_OK) room = 0;
            if (room == 0) return;  // leave the data in the CDC FIFO (flow control towards the host)
        } else {
            room = sizeof buf;      // closed/unconfigured: discard
        }
        if (room > sizeof buf) room = sizeof buf;
        if (tinyusb_cdcacm_read(i, buf, room, &n) != ESP_OK || n == 0) return;
        if (active[i]) uart_write_bytes(uart_num[i], buf, n);
    }
}

static void uart_to_usb(int i)
{
    uint8_t buf[64];
    if (!active[i]) return;
    for (;;) {
        size_t room = tud_cdc_n_write_available(i);
        if (room == 0) break;
        if (room > sizeof buf) room = sizeof buf;
        int n = uart_read_bytes(uart_num[i], buf, room, 0);
        if (n <= 0) break;
        tinyusb_cdcacm_write_queue(i, buf, n);
    }
    tinyusb_cdcacm_write_flush(i, 0);
}

static void pump_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (download_request) enter_download_mode();
        if (tud_mounted()) {
            xSemaphoreTake(lock, portMAX_DELAY);
            for (int i = 0; i < UART_BRIDGE_COUNT; i++) { usb_to_uart(i); uart_to_usb(i); }
            xSemaphoreGive(lock);
        }
        vTaskDelay(pdMS_TO_TICKS(PUMP_PERIOD_MS) ? pdMS_TO_TICKS(PUMP_PERIOD_MS) : 1);  // >= 1 tick: at 100 Hz, 2 ms rounds to 0 and the task never yields
    }
}

void uart_bridge_init(void)
{
    lock = xSemaphoreCreateMutex();
    for (int i = 0; i < UART_BRIDGE_COUNT; i++) {
        uart_config_t c = {.baud_rate = DEFAULT_BAUD, .data_bits = UART_DATA_8_BITS, .parity = UART_PARITY_DISABLE,
                           .stop_bits = UART_STOP_BITS_1, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
                           .source_clk = UART_SCLK_DEFAULT};
        ESP_ERROR_CHECK(uart_driver_install(uart_num[i], UART_RX_RING, UART_TX_RING, 0, NULL, 0));
        ESP_ERROR_CHECK(uart_param_config(uart_num[i], &c));  // pins untouched: stay inputs until apply()
        tinyusb_config_cdcacm_t acm = {.cdc_port = (tinyusb_cdcacm_itf_t)i,
                                       .callback_line_state_changed = on_line_state,
                                       .callback_line_coding_changed = on_line_coding};
        ESP_ERROR_CHECK(tinyusb_cdcacm_init(&acm));
    }
    xTaskCreate(pump_task, "uart_bridge", 3072, NULL, 5, NULL);
}
#endif
