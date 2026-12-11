// SPDX-License-Identifier: MIT OR Apache-2.0
// The image lives in the RP2040's flash: sector 0 of the store = header, sectors 1..12 = image.
#include <string.h>

#include "board.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/regs/addressmap.h"
#include "slg47910.h"
#include "store.h"

#define IMG_SECTORS ((SLG_IMAGE_SIZE + FLASH_SECTOR_SIZE - 1) / FLASH_SECTOR_SIZE)
#define HDR_OFF  BOARD_STORE_OFFSET
#define IMG_OFF  (BOARD_STORE_OFFSET + FLASH_SECTOR_SIZE)
_Static_assert(IMG_SECTORS * FLASH_SECTOR_SIZE <= 0x10000u - FLASH_SECTOR_SIZE, "store too small");

extern char __flash_binary_end;

const uint8_t *store_get(void)
{
    const store_header_t *h = (const store_header_t *)(XIP_BASE + HDR_OFF);
    const uint8_t *img = (const uint8_t *)(XIP_BASE + IMG_OFF);
    return store_header_ok(h, img, SLG_IMAGE_SIZE) && h->length == SLG_IMAGE_SIZE ? img : NULL;
}

static void erase(uint32_t off)
{
    uint32_t s = save_and_disable_interrupts();
    flash_range_erase(off, FLASH_SECTOR_SIZE);
    restore_interrupts(s);
}
static void program(uint32_t off, const uint8_t *d)  // one page
{
    uint32_t s = save_and_disable_interrupts();
    flash_range_program(off, d, FLASH_PAGE_SIZE);
    restore_interrupts(s);
}

int store_put(const uint8_t *img, size_t n)
{
    if (n != SLG_IMAGE_SIZE) return 2;
    // Never overwrite the firmware itself.
    if ((uintptr_t)&__flash_binary_end > XIP_BASE + HDR_OFF) return 1;
    erase(HDR_OFF);  // invalidates the stored image first
    for (uint32_t s = 0; s < IMG_SECTORS; s++) erase(IMG_OFF + s * FLASH_SECTOR_SIZE);
    uint8_t page[FLASH_PAGE_SIZE];
    for (uint32_t o = 0; o < SLG_IMAGE_SIZE; o += FLASH_PAGE_SIZE) {
        uint32_t k = SLG_IMAGE_SIZE - o < FLASH_PAGE_SIZE ? SLG_IMAGE_SIZE - o : FLASH_PAGE_SIZE;
        memset(page, 0xFF, sizeof page);
        memcpy(page, img + o, k);
        program(IMG_OFF + o, page);
    }
    if (memcmp((const void *)(XIP_BASE + IMG_OFF), img, SLG_IMAGE_SIZE) != 0) return 3;
    store_header_t h = store_make_header(img, n);
    uint8_t hp[FLASH_PAGE_SIZE];
    memset(hp, 0xFF, sizeof hp);
    memcpy(hp, &h, sizeof h);
    program(HDR_OFF, hp);
    return store_get() != NULL ? 0 : 3;
}
