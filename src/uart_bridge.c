// SPDX-License-Identifier: MIT OR Apache-2.0
// Structure (ring buffer, CDC line coding, 1200-baud BOOTSEL) adapted from
// zapta/pico2-ice-usb-dfu src/uart_bridge.c (MIT OR Apache-2.0).
// Port 0: hardware uart0, interrupt receive. Port 1: PIO UART (8N1), polled.
#include "uart_bridge.h"

#include "board.h"
#include "fpga_uart.pio.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "hardware/uart.h"
#include "pico/bootrom.h"
#include "tusb.h"

#define DEFAULT_BAUD 115200
#define BOOTSEL_MAGIC_BAUD 1200
#define RX_BUFFER_SIZE 4096  // power of two

static uint8_t rx_buffer[UART_BRIDGE_COUNT][RX_BUFFER_SIZE];
static volatile uint32_t rx_head[UART_BRIDGE_COUNT], rx_tail[UART_BRIDGE_COUNT];
static bool dtr[UART_BRIDGE_COUNT], configured, active[UART_BRIDGE_COUNT];

static const unsigned tx_pin[2] = {BOARD_UART0_TX_PIN, BOARD_UART1_TX_PIN};
#ifdef PIO_LOOPBACK_TEST  // bench only: UART1 receives its own TX pin (tests the PIO programs without the FPGA)
static const unsigned rx_pin[2] = {BOARD_UART0_RX_PIN, BOARD_UART1_TX_PIN};
#else
static const unsigned rx_pin[2] = {BOARD_UART0_RX_PIN, BOARD_UART1_RX_PIN};
#endif

static PIO pio = pio0;
static unsigned sm_tx, sm_rx;

static void push_byte(int i, uint8_t c)
{
    uint32_t head = rx_head[i];
    if (head - rx_tail[i] < RX_BUFFER_SIZE) {
        rx_buffer[i][head % RX_BUFFER_SIZE] = c;
        rx_head[i] = head + 1;
    }  // else the host is too slow: drop
}

static void uart0_irq(void)
{
    while (uart_is_readable(BOARD_UART0)) {
        uint8_t c = (uint8_t)uart_get_hw(BOARD_UART0)->dr;
        if (active[0]) push_byte(0, c);
    }
}

static void pio_set_baud(unsigned baud)
{
    float div = (float)clock_get_hz(clk_sys) / (8.0f * (float)baud);
    pio_sm_set_clkdiv(pio, sm_tx, div);
    pio_sm_set_clkdiv(pio, sm_rx, div);
    pio_sm_clkdiv_restart(pio, sm_tx);
    pio_sm_clkdiv_restart(pio, sm_rx);
}

// Pins are driven only while active; otherwise plain inputs (the pads may be FPGA outputs).
static void apply(int i)
{
    bool want = configured && dtr[i];
    if (want == active[i]) return;
    active[i] = want;
    if (i == 0) {
        if (want) {
            while (uart_is_readable(BOARD_UART0)) (void)uart_get_hw(BOARD_UART0)->dr;
            gpio_set_function(tx_pin[0], GPIO_FUNC_UART);
            gpio_set_function(rx_pin[0], GPIO_FUNC_UART);
            gpio_pull_up(rx_pin[0]);
        } else {
            gpio_init(tx_pin[0]);
            gpio_init(rx_pin[0]);
        }
    } else if (want) {
        pio_sm_clear_fifos(pio, sm_rx);
        pio_sm_set_pins_with_mask(pio, sm_tx, 1u << tx_pin[1], 1u << tx_pin[1]);  // idle high
        pio_sm_set_consecutive_pindirs(pio, sm_tx, tx_pin[1], 1, true);
        pio_gpio_init(pio, tx_pin[1]);
        if (rx_pin[1] != tx_pin[1]) pio_sm_set_consecutive_pindirs(pio, sm_rx, rx_pin[1], 1, false);
        pio_gpio_init(pio, rx_pin[1]);
        gpio_pull_up(rx_pin[1]);
    } else {
        gpio_init(tx_pin[1]);
        gpio_init(rx_pin[1]);
    }
}

void uart_bridge_link(bool c)
{
    configured = c;
    for (int i = 0; i < UART_BRIDGE_COUNT; i++) apply(i);
}

void uart_bridge_init(void)
{
    uart_init(BOARD_UART0, DEFAULT_BAUD);
    uart_set_hw_flow(BOARD_UART0, false, false);
    uart_set_fifo_enabled(BOARD_UART0, true);
    irq_set_exclusive_handler(UART_IRQ_NUM(BOARD_UART0), uart0_irq);
    irq_set_enabled(UART_IRQ_NUM(BOARD_UART0), true);
    uart_set_irq_enables(BOARD_UART0, true, false);

    sm_tx = pio_claim_unused_sm(pio, true);
    sm_rx = pio_claim_unused_sm(pio, true);
    uint off_tx = pio_add_program(pio, &uart_tx_program);
    uint off_rx = pio_add_program(pio, &uart_rx_program);
    pio_sm_config c = uart_tx_program_get_default_config(off_tx);
    sm_config_set_out_shift(&c, true, false, 32);
    sm_config_set_out_pins(&c, tx_pin[1], 1);
    sm_config_set_set_pins(&c, tx_pin[1], 1);
    sm_config_set_sideset_pins(&c, tx_pin[1]);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    pio_sm_init(pio, sm_tx, off_tx, &c);
    c = uart_rx_program_get_default_config(off_rx);
    sm_config_set_in_pins(&c, rx_pin[1]);
    sm_config_set_jmp_pin(&c, rx_pin[1]);
    sm_config_set_in_shift(&c, true, false, 32);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
    pio_sm_init(pio, sm_rx, off_rx, &c);
    pio_set_baud(DEFAULT_BAUD);
    pio_sm_set_enabled(pio, sm_tx, true);
    pio_sm_set_enabled(pio, sm_rx, true);
}

static void usb_to_uart(int itf)
{
    uint8_t c;
    if (itf == 0) {
        while (tud_cdc_n_available(itf) && uart_is_writable(BOARD_UART0)) {
            if (tud_cdc_n_read(itf, &c, 1) != 1) break;
            if (active[0]) uart_get_hw(BOARD_UART0)->dr = c;
        }
    } else {
        while (tud_cdc_n_available(itf) && !pio_sm_is_tx_fifo_full(pio, sm_tx)) {
            if (tud_cdc_n_read(itf, &c, 1) != 1) break;
            if (active[1]) pio_sm_put(pio, sm_tx, c);
        }
    }
}

static void uart_to_usb(int itf)
{
    if (itf == 1) {
        while (!pio_sm_is_rx_fifo_empty(pio, sm_rx)) {
            uint8_t c = (uint8_t)(pio_sm_get(pio, sm_rx) >> 24);
            if (active[1]) push_byte(1, c);
        }
    }
    uint32_t tail = rx_tail[itf], count = rx_head[itf] - tail;
    if (count == 0) return;
    uint32_t start = tail % RX_BUFFER_SIZE;
    if (count > RX_BUFFER_SIZE - start) count = RX_BUFFER_SIZE - start;
    uint32_t room = tud_cdc_n_write_available(itf);
    if (count > room) count = room;
    if (count > 0) {
        tud_cdc_n_write(itf, &rx_buffer[itf][start], count);
        tud_cdc_n_write_flush(itf);
        rx_tail[itf] = tail + count;
    }
}

void uart_bridge_task(void)
{
    if (!tud_mounted()) return;
    for (int i = 0; i < UART_BRIDGE_COUNT; i++) {
        usb_to_uart(i);
        uart_to_usb(i);
    }
}

// --- TinyUSB callbacks ---
void tud_cdc_line_state_cb(uint8_t itf, bool d, bool rts)
{
    (void)rts;
    if (itf >= UART_BRIDGE_COUNT) return;
    dtr[itf] = d;
    apply(itf);
}

void tud_cdc_line_coding_cb(uint8_t itf, cdc_line_coding_t const *coding)
{
    if (itf >= UART_BRIDGE_COUNT) return;
    if (coding->bit_rate == BOOTSEL_MAGIC_BAUD) reset_usb_boot(0, 0);  // doesn't return
#ifdef OFF_RT  // bench: CDC0 baud 10000+ms sets the EN/PWR-low time of the next FPGA load
    if (itf == 0 && coding->bit_rate >= 10000 && coding->bit_rate <= 20000) { extern volatile unsigned slg_off_ms_rt; slg_off_ms_rt = coding->bit_rate - 10000; return; }
#endif
#ifdef COUNTER_PROBE  // bench: baud 7000+n on CDC0 selects loader variant n (see slg_variant)
    if (itf == 0 && coding->bit_rate >= 7000 && coding->bit_rate < 7256) { extern volatile unsigned slg_variant; slg_variant = coding->bit_rate - 7000; return; }
#endif
#ifdef PIN_PROBE  // bench: baud 8300/8301 = vendor gpio_extender_14pin SPI test (data high/low), 8302 = off
    if (itf == 0 && coding->bit_rate >= 8300 && coding->bit_rate < 8305) { extern volatile unsigned pp_spi; pp_spi = coding->bit_rate == 8302 ? 0 : coding->bit_rate - 8299; return; }
#endif
#ifdef PIN_PROBE  // bench: baud 8400 = FPGA power off (EN and PWR held low), to see whether the FPGA loads a line
    if (itf == 0 && coding->bit_rate == 8400) {
        gpio_init(BOARD_FPGA_EN_PIN); gpio_put(BOARD_FPGA_EN_PIN, 0); gpio_set_dir(BOARD_FPGA_EN_PIN, GPIO_OUT);
        gpio_init(BOARD_FPGA_PWR_PIN); gpio_put(BOARD_FPGA_PWR_PIN, 0); gpio_set_dir(BOARD_FPGA_PWR_PIN, GPIO_OUT);
        return;
    }
#endif
#ifdef PIN_PROBE  // bench: baud 8000+n on CDC0 makes the pin probe drive RP GPIO n (0 = off)
    if (itf == 0 && coding->bit_rate >= 8000 && coding->bit_rate < 8300) { extern volatile unsigned pp_drive, pp_mode, pp_spi; pp_spi = 0; pp_drive = (coding->bit_rate - 8000) % 100; pp_mode = (coding->bit_rate - 8000) / 100; return; }
#endif
    if (itf == 1) {
        pio_set_baud(coding->bit_rate);  // 8N1 only
        return;
    }
    uart_set_baudrate(BOARD_UART0, coding->bit_rate);
    unsigned bits = coding->data_bits < 5 || coding->data_bits > 8 ? 8 : coding->data_bits;
    unsigned stop = coding->stop_bits == CDC_LINE_CODING_STOP_BITS_2 ? 2 : 1;
    uart_parity_t par = coding->parity == CDC_LINE_CODING_PARITY_ODD  ? UART_PARITY_ODD
                      : coding->parity == CDC_LINE_CODING_PARITY_EVEN ? UART_PARITY_EVEN
                                                                      : UART_PARITY_NONE;
    uart_set_format(BOARD_UART0, bits, stop, par);
}
