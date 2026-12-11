// SPDX-License-Identifier: MIT OR Apache-2.0
#ifndef FPGA_H
#define FPGA_H
#include <stdbool.h>
#include <stdint.h>
#include "slg47910.h"
void fpga_init(void);                         // hold in reset
bool fpga_configure(const uint8_t *img);      // SLG_IMAGE_SIZE bytes, validated
bool fpga_is_configured(void);
extern volatile uint32_t fpga_config_count;  // bench: number of fpga_configure() calls
#endif
