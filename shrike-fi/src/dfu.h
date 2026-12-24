// SPDX-License-Identifier: MIT OR Apache-2.0
#ifndef DFU_H
#define DFU_H
#include "dfu_core.h"
void dfu_init(void);
void dfu_task(void);
bool dfu_busy(void);
bool dfu_failed(void);
#endif
