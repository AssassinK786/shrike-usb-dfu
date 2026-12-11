// SPDX-License-Identifier: MIT OR Apache-2.0
// Shrike Lite (RP2040 + SLG47910): every pin number. Source: Vicharak
// docs/shrike_pinouts.md and the ShrikeFlash/MicroPython flasher.
#ifndef BOARD_H
#define BOARD_H
#define BOARD_FPGA_EN_PIN    13  // reset/enable
#define BOARD_FPGA_PWR_PIN   12
// Link bus = SPI0 during configuration, FPGA pads afterwards.
#define BOARD_SPI            spi0
#define BOARD_SPI_MISO_PIN   0   // <- FPGA GPIO6 (also uart0 TX)
#define BOARD_SPI_SS_PIN     1   // -> FPGA GPIO4 (also uart0 RX)
#define BOARD_SPI_SCK_PIN    2   // -> FPGA GPIO3
#define BOARD_SPI_MOSI_PIN   3   // -> FPGA GPIO5

// Serial port 0: hardware uart0. RP TX -> FPGA GPIO6 (FPGA input); RP RX <- FPGA GPIO4 (FPGA output).
#define BOARD_UART0          uart0
#define BOARD_UART0_TX_PIN   0
#define BOARD_UART0_RX_PIN   1
// Serial port 1: PIO UART (8N1). RP TX (GPIO15) -> FPGA GPIO17 (works).
// RP RX: FPGA GPIO18 -> RP GPIO14 never drives on this board (NOTES_gpio18.md), so the default RX is
// RP GPIO2 <- FPGA GPIO3 (the former SPI SCK net, a proven FPGA output). CMake -DCDC1_RX_PIN=<2|3|14>:
// 2 = FPGA GPIO3 (default), 3 = FPGA GPIO5 (former MOSI), 14 = FPGA GPIO18 (original, dead).
// RP GPIO2/3 have no UART RX function, so the PIO UART RX is used in every case.
#define BOARD_UART1_TX_PIN   15
#ifndef BOARD_UART1_RX_PIN
#define BOARD_UART1_RX_PIN   2
#endif
#define BOARD_LED_PIN        4   // MCU LED, active high
// No MCU->FPGA clock net: the FPGA uses its internal 50 MHz oscillator.
// Flash store: 64 KB at 1 MB (valid for the 2 MB and 4 MB parts; firmware is far below, and it avoids the
// top 512 KB where the Arduino-Pico LittleFS of the shrike_rtos stages lives).
#define BOARD_STORE_OFFSET   0x100000u
#endif
