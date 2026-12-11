// SPDX-License-Identifier: MIT OR Apache-2.0
// Format of the image kept in the RP2040's flash (no SDK includes).
#ifndef STORE_H
#define STORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define STORE_MAGIC 0x31475353u  // "SSG1"
typedef struct {
    uint32_t magic;
    uint32_t length;
    uint32_t crc32;
} store_header_t;

uint32_t store_crc32(const uint8_t *d, size_t n);
store_header_t store_make_header(const uint8_t *img, size_t n);
// True if the header is intact and the CRC of image[0..length) matches.
bool store_header_ok(const store_header_t *h, const uint8_t *img, size_t max_len);

// Flash backend (store_rp2040.c): the validated image, or NULL if none/corrupt.
const uint8_t *store_get(void);
// 0 ok, 1 erase failed, 2 write failed, 3 verify failed.
int store_put(const uint8_t *img, size_t n);
#endif
