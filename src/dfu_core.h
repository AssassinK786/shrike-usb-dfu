// SPDX-License-Identifier: MIT OR Apache-2.0
// DFU session logic for the two alternates. No SDK includes; the numeric
// status values are the DFU 1.1 ones (same as TinyUSB's DFU_STATUS_*).
#ifndef DFU_CORE_H
#define DFU_CORE_H
#include <stdbool.h>
#include <stdint.h>

#define DFU_ALT_FLASH 0
#define DFU_ALT_CRAM  1
#define DFU_ALT_COUNT 2

enum {
    DFUC_OK = 0x00, DFUC_ERR_TARGET = 0x01, DFUC_ERR_FILE = 0x02, DFUC_ERR_WRITE = 0x03,
    DFUC_ERR_ERASE = 0x04, DFUC_ERR_VERIFY = 0x07, DFUC_ERR_FIRMWARE = 0x0A,
};

typedef struct {
    bool (*configure)(const uint8_t *img);    // reset + load the FPGA
    int (*store)(const uint8_t *img);         // 0 ok, 1 erase, 2 write, 3 verify
    const uint8_t *(*stored)(void);           // stored image or NULL
} dfuc_ops_t;

void dfuc_init(const dfuc_ops_t *ops);
uint8_t dfuc_download(uint8_t alt, uint16_t block, const uint8_t *data, uint16_t len);
uint8_t dfuc_manifest(uint8_t alt);
uint16_t dfuc_upload(uint8_t alt, uint16_t block, uint8_t *out, uint16_t len);
void dfuc_abort(void);
bool dfuc_active(void);  // a session is in progress
#endif
