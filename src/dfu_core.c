// SPDX-License-Identifier: MIT OR Apache-2.0
// Session structure adapted from zapta/pico2-ice-usb-dfu src/dfu.c (MIT OR Apache-2.0).
#include "dfu_core.h"

#include <string.h>

#include "slg47910.h"

static const dfuc_ops_t *ops;
static uint8_t image[SLG_IMAGE_SIZE];
static uint32_t used;        // bytes received (download) or sent (upload)
static bool active, head_ok;
static uint8_t cur_alt;

void dfuc_init(const dfuc_ops_t *o) { ops = o; active = false; used = 0; }
bool dfuc_active(void) { return active; }
void dfuc_abort(void) { active = false; used = 0; head_ok = false; }

static uint8_t fail(uint8_t st) { dfuc_abort(); return st; }

static uint8_t commit(uint8_t alt)
{
    if (slg_validate(image, used) != SLG_OK) return DFUC_ERR_FILE;
    if (alt == DFU_ALT_FLASH) {
        int r = ops->store(image);
        if (r == 1) return DFUC_ERR_ERASE;
        if (r == 2) return DFUC_ERR_WRITE;
        if (r == 3) return DFUC_ERR_VERIFY;
    }
    return ops->configure(image) ? DFUC_OK : DFUC_ERR_FIRMWARE;
}

uint8_t dfuc_download(uint8_t alt, uint16_t block, const uint8_t *data, uint16_t len)
{
    if (alt >= DFU_ALT_COUNT) return DFUC_ERR_TARGET;
    if (block == 0) {
        dfuc_abort();
        active = true;
        cur_alt = alt;
    } else if (!active || alt != cur_alt) {
        return fail(DFUC_ERR_FILE);
    }
    if (used + len > SLG_IMAGE_SIZE) return fail(DFUC_ERR_FILE);
    memcpy(image + used, data, len);
    used += len;
    if (!head_ok && used >= SLG_HEAD_LEN) {
        if (slg_check_head(image, used) != SLG_OK) return fail(DFUC_ERR_FILE);
        head_ok = true;
    } else if (!head_ok && slg_check_head(image, used) != SLG_OK) {
        return fail(DFUC_ERR_FILE);  // early rejection of a wrong file
    }
    if (used == SLG_IMAGE_SIZE) {
        uint8_t r = commit(alt);
        dfuc_abort();  // session over, committed or not
        return r;
    }
    return DFUC_OK;
}

uint8_t dfuc_manifest(uint8_t alt)
{
    (void)alt;
    // Still active: the file ended before the full image.
    return active ? fail(DFUC_ERR_FILE) : DFUC_OK;
}

uint16_t dfuc_upload(uint8_t alt, uint16_t block, uint8_t *out, uint16_t len)
{
    if (alt != DFU_ALT_FLASH) return 0;  // CRAM can't be read back
    const uint8_t *s = ops->stored();
    if (s == NULL) return 0;
    if (block == 0) used = 0;
    uint32_t n = SLG_IMAGE_SIZE - used;
    if (n > len) n = len;
    memcpy(out, s + used, n);
    used += n;
    if (n < len) used = 0;
    return (uint16_t)n;
}
