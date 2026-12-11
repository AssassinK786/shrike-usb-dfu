// SPDX-License-Identifier: MIT OR Apache-2.0
#include "store.h"

uint32_t store_crc32(const uint8_t *d, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *d++;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

store_header_t store_make_header(const uint8_t *img, size_t n)
{
    store_header_t h = {STORE_MAGIC, (uint32_t)n, store_crc32(img, n)};
    return h;
}

bool store_header_ok(const store_header_t *h, const uint8_t *img, size_t max_len)
{
    return h->magic == STORE_MAGIC && h->length > 0 && h->length <= max_len &&
           store_crc32(img, h->length) == h->crc32;
}
