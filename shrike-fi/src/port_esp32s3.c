// SPDX-License-Identifier: MIT OR Apache-2.0
// slg_port_t for the Shrike-Fi (ESP32-S3) and the glue that loads the FPGA.
// Sequence (NOTES_fi_startup.md): SS,EN,PWR low 100 ms; EN,PWR high 100 ms; SS pulse 2 ms; stream 1.6 MHz mode 0;
// SS high 100 ms. SS is held LOW through the power cycle (slg_configure does it), no extra EN/PWR pulse.
// After the load the four shared bus pins are released as inputs (the running design may drive them).
#include <string.h>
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
#ifndef BITBANG
#define BITBANG 0   // 1: plain-GPIO bit-bang like DiscoBSD /dev/fpga (no SPI peripheral); 0: SPI2 host
#endif
#ifndef BB_HALF_CYC
#define BB_HALF_CYC 120   // CPU cycles per half clock period (240 MHz: 0.5 us -> ~1 MHz)
#endif

static bool configured;
static spi_device_handle_t dev;
volatile uint32_t fpga_config_count;

static void out(int pin, bool v)
{
    gpio_set_level(pin, v);                       // latch first, no glitch
    gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT);
}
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
static void bb_drive(int pin, int lv)
{
    gpio_set_level(pin, lv);
    esp_rom_gpio_connect_out_signal(pin, SIG_GPIO_OUT_IDX, false, false);
    gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT);
}
static inline void bb_wait(uint32_t cyc) { uint32_t t0 = esp_cpu_get_cycle_count(); while ((uint32_t)(esp_cpu_get_cycle_count() - t0) < cyc) {} }
static bool spi_begin(void)
{
#if BITBANG
    bb_drive(BOARD_SPI_SCK_PIN, 0); bb_drive(BOARD_SPI_MOSI_PIN, 0);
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
            bb_wait(BB_HALF_CYC);
            gpio_ll_set_level(&GPIO, BOARD_SPI_SCK_PIN, 1);
            bb_wait(BB_HALF_CYC);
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
static const slg_port_t port = {set_pins, delay_us, spi_begin, spi_write, spi_end};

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
    uart_bridge_link(configured);
    fpga_config_count++;
    return configured;
}
bool fpga_is_configured(void) { return configured; }
