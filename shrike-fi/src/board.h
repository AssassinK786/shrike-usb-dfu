// SPDX-License-Identifier: MIT OR Apache-2.0
// Shrike-Fi (ESP32-S3FN8 + SLG47910): pin numbers. Source: Vicharak docs shrike_pinouts.md (Shrike-fi table), schematic.
#ifndef BOARD_H
#define BOARD_H
#define BOARD_FPGA_EN_PIN    9
#define BOARD_FPGA_PWR_PIN   8
#define BOARD_SPI_SCK_PIN    12  // -> FPGA GPIO3
#define BOARD_SPI_SS_PIN     10  // -> FPGA GPIO4
#define BOARD_SPI_MOSI_PIN   11  // -> FPGA GPIO5
#define BOARD_SPI_MISO_PIN   13  // <- FPGA GPIO6
#define BOARD_LED_PIN        21  // MCU LED
// Serial bridges (S3 UART1/UART2 through the GPIO matrix). The pads are the config pins; they are only claimed
// after configuration while the host has the port open (uart_bridge_esp32.c).
// CDC0: same FPGA pads as the Lite (FPGA GPIO4 = FPGA TX -> S3 RX, FPGA GPIO6 = FPGA RX <- S3 TX).
#ifndef BOARD_UART0_TX_PIN
#define BOARD_UART0_TX_PIN   13  // -> FPGA GPIO6 (MISO pad during config)
#endif
#ifndef BOARD_UART0_RX_PIN
#define BOARD_UART0_RX_PIN   10  // <- FPGA GPIO4 (SS pad during config)
#endif
// CDC1: FPGA GPIO17/GPIO18 are header-only on the Fi (no S3 link), so the Lite pads cannot be used. Default: the
// Lite's CDC1 RX choice (FPGA GPIO3 = S3 12, SCK pad) and FPGA GPIO5 = S3 11 (MOSI pad) as S3 TX -> FPGA RX.
// UNCERTAIN: needs its own FPGA pin file; set to -1 to leave a direction unconnected.
#ifndef BOARD_UART1_TX_PIN
#define BOARD_UART1_TX_PIN   11
#endif
#ifndef BOARD_UART1_RX_PIN
#define BOARD_UART1_RX_PIN   12
#endif
#endif
