// SPDX-License-Identifier: MIT OR Apache-2.0
// The image lives in the data partition "store" (type data, subtype 0x40, 64 KB): sector 0 = header, sectors 1..12 = image.
#include <string.h>
#include "esp_partition.h"
#include "slg47910.h"
#include "store.h"

#define SECT 4096u
#define IMG_SECTORS ((SLG_IMAGE_SIZE + SECT - 1) / SECT)
static const esp_partition_t *part;
static uint8_t image[SLG_IMAGE_SIZE];

static bool open_part(void)
{
    if (!part) part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "store");
    return part != NULL;
}
const uint8_t *store_get(void)
{
    if (!open_part()) return NULL;
    store_header_t h;
    if (esp_partition_read(part, 0, &h, sizeof h) != ESP_OK) return NULL;
    if (h.magic != STORE_MAGIC || h.length != SLG_IMAGE_SIZE) return NULL;
    if (esp_partition_read(part, SECT, image, SLG_IMAGE_SIZE) != ESP_OK) return NULL;  // RAM copy (no mmap lifetime issues)
    return store_header_ok(&h, image, SLG_IMAGE_SIZE) ? image : NULL;
}
int store_put(const uint8_t *img, size_t n)
{
    if (n != SLG_IMAGE_SIZE || !open_part() || part->size < (1 + IMG_SECTORS) * SECT) return 1;
    if (esp_partition_erase_range(part, 0, (1 + IMG_SECTORS) * SECT) != ESP_OK) return 1;   // header goes first: store invalid
    if (esp_partition_write(part, SECT, img, n) != ESP_OK) return 2;
    static uint8_t chk[SLG_IMAGE_SIZE];
    if (esp_partition_read(part, SECT, chk, n) != ESP_OK || memcmp(chk, img, n)) return 3;
    store_header_t h = store_make_header(img, n);
    if (esp_partition_write(part, 0, &h, sizeof h) != ESP_OK) return 2;
    return store_get() ? 0 : 3;
}

// Serial protocol (ser_esp.c): invalidate the stored image (erase the header sector).
int store_erase(void)
{
    if (!open_part()) return 1;
    return esp_partition_erase_range(part, 0, SECT) == ESP_OK ? 0 : 1;
}
