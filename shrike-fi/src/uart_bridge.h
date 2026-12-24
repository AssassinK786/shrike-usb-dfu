// SPDX-License-Identifier: MIT OR Apache-2.0
#ifndef UART_BRIDGE_H
#define UART_BRIDGE_H
#include <stdbool.h>
#define UART_BRIDGE_COUNT 2
// Call after tinyusb_driver_install(). Registers the two CDC ports and starts the pump task.
void uart_bridge_init(void);
// FPGA configured or not: pins are inputs unless the FPGA is configured and the host has the port open (DTR).
void uart_bridge_link(bool configured);
#endif
