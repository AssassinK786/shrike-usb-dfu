// SPDX-License-Identifier: MIT OR Apache-2.0
// slg_port_t for the Shrike Lite, and the glue that loads the FPGA.
#include "fpga.h"

#include "board.h"
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "pico/time.h"
#include "slg47910.h"
#include "uart_bridge.h"

static bool configured;
volatile uint32_t fpga_config_count;

#ifdef OLD_GPIO_OUT  // bench: original behaviour, gpio_init() turns the pin into an input for a moment
static void out(unsigned pin, bool v) { gpio_init(pin); gpio_put(pin, v); gpio_set_dir(pin, GPIO_OUT); }
#else
// Latch first, then enable the driver: no float glitch on EN/PWR/SS when a pin that is already an output is
// set again (gpio_init() would turn it into an input for a moment).
static void out(unsigned pin, bool v)
{
    gpio_put(pin, v);
    gpio_set_dir(pin, GPIO_OUT);
    gpio_set_function(pin, GPIO_FUNC_SIO);
}
#endif

static void delay_us0(uint32_t us) { sleep_us(us); }
#ifdef SLG_LEGACY_LOAD
static void set_pins(bool en, bool pwr, bool ss)
{
    out(BOARD_FPGA_EN_PIN, en);
    out(BOARD_FPGA_PWR_PIN, pwr);
    out(BOARD_SPI_SS_PIN, ss);
}
static bool spi_begin(void)
{
    spi_init(BOARD_SPI, SLG_SPI_HZ);
    spi_set_format(BOARD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(BOARD_SPI_SCK_PIN, GPIO_FUNC_SPI);
    gpio_set_function(BOARD_SPI_MOSI_PIN, GPIO_FUNC_SPI);
    gpio_set_function(BOARD_SPI_MISO_PIN, GPIO_FUNC_SPI);
    return true;
}
static bool spi_write(const uint8_t *d, size_t n)
{
    return spi_write_blocking(BOARD_SPI, d, n) == (int)n;
}
#ifdef COUNTER_PROBE
extern volatile unsigned slg_variant;
#endif
static void spi_end(void)
{
#ifdef COUNTER_PROBE
    if (slg_variant & 4) { gpio_put(BOARD_SPI_SS_PIN, 1); return; }  // vendor style: SPI block and SS stay as they are
#endif
    spi_deinit(BOARD_SPI);
    // Hand the shared pins back to the FPGA: inputs.
    gpio_init(BOARD_SPI_SCK_PIN); gpio_init(BOARD_SPI_MOSI_PIN);
    gpio_init(BOARD_SPI_MISO_PIN); gpio_init(BOARD_SPI_SS_PIN);
#ifdef HOLD_SPI_IDLE  // bench: keep SCK/MOSI driven low after configuring (the vendor library leaves them on the SPI block)
    gpio_put(BOARD_SPI_SCK_PIN, 0); gpio_set_dir(BOARD_SPI_SCK_PIN, GPIO_OUT);
    gpio_put(BOARD_SPI_MOSI_PIN, 0); gpio_set_dir(BOARD_SPI_MOSI_PIN, GPIO_OUT);
#endif
}

#endif
// Common load sequence (slg47910.c): plain GPIO bit-bang, CONFIG (MISO pad) a plain input without pull.
static void bb_drive(slg_pin_t pin, bool v)
{
    static const uint8_t pins[] = {
        [SLG_PIN_SS] = BOARD_SPI_SS_PIN, [SLG_PIN_SCK] = BOARD_SPI_SCK_PIN, [SLG_PIN_MOSI] = BOARD_SPI_MOSI_PIN,
        [SLG_PIN_EN] = BOARD_FPGA_EN_PIN, [SLG_PIN_PWR] = BOARD_FPGA_PWR_PIN};
    out(pins[pin], v);
}
static void float_in(unsigned pin)
{
    gpio_init(pin);   // SIO, input, output latch 0
    gpio_disable_pulls(pin);
}
static void bb_config_input(void) { float_in(BOARD_SPI_MISO_PIN); }
static bool bb_config_level(void) { return gpio_get(BOARD_SPI_MISO_PIN); }
static void bb_clock_bit(bool mosi)   // ~330 kHz, the timing of the board-tested handshake program
{
    gpio_put(BOARD_SPI_MOSI_PIN, mosi); sleep_us(1);
    gpio_put(BOARD_SPI_SCK_PIN, 1); sleep_us(1);
    gpio_put(BOARD_SPI_SCK_PIN, 0); sleep_us(1);
}
static void bb_release(void)
{
    float_in(BOARD_SPI_SCK_PIN); float_in(BOARD_SPI_MOSI_PIN); float_in(BOARD_SPI_SS_PIN); float_in(BOARD_SPI_MISO_PIN);
}
static uint32_t bb_now_us(void) { return time_us_32(); }
static const slg_bb_port_t bb_port = {bb_drive, bb_config_input, bb_config_level, bb_clock_bit, bb_release, delay_us0, bb_now_us};

#ifdef SLG_LEGACY_LOAD
static const slg_port_t port = {set_pins, delay_us0, spi_begin, spi_write, spi_end, &bb_port};
#else
static const slg_port_t port = {NULL, NULL, NULL, NULL, NULL, &bb_port};
#endif

void fpga_init(void)
{
    // Hold the FPGA in reset until an image is loaded.
    out(BOARD_FPGA_EN_PIN, 0);
    out(BOARD_FPGA_PWR_PIN, 0);
    configured = false;
}

bool fpga_configure(const uint8_t *img)
{
    uart_bridge_link(false);
    configured = slg_configure(&port, img, SLG_IMAGE_SIZE);
    uart_bridge_link(configured);
    fpga_config_count++;
    return configured;
}

bool fpga_is_configured(void) { return configured; }
