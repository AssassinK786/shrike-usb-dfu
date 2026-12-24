#ifndef SERIAL_DFU  // not part of the serial (CH9102) build
// SPDX-License-Identifier: MIT OR Apache-2.0
// TinyUSB DFU callbacks over dfu_core. Each block is handled synchronously
// and reported with tud_dfu_finish_flashing() (same scheme as
// zapta/pico2-ice-usb-dfu src/dfu.c, MIT OR Apache-2.0).
#include "dfu.h"

#include "fpga.h"
#include "esp_timer.h"
#include "store.h"
#include "tusb.h"

#define SESSION_IDLE_MS 2000
_Static_assert((int)DFUC_ERR_FIRMWARE == (int)DFU_STATUS_ERR_FIRMWARE && (int)DFUC_ERR_FILE == (int)DFU_STATUS_ERR_FILE &&
               (int)DFUC_ERR_VERIFY == (int)DFU_STATUS_ERR_VERIFY && (int)DFUC_ERR_WRITE == (int)DFU_STATUS_ERR_WRITE,
               "status codes");

static int64_t last_request;
static bool last_failed;  // the last download or manifest ended in an error
static int store_image(const uint8_t *img) { return store_put(img, SLG_IMAGE_SIZE); }
static const dfuc_ops_t ops = {fpga_configure, store_image, store_get};

void dfu_init(void) { dfuc_init(&ops); }
bool dfu_busy(void) { return dfuc_active(); }
bool dfu_failed(void) { return last_failed; }

void dfu_task(void)
{
    if (dfuc_active() && (esp_timer_get_time() - last_request) > SESSION_IDLE_MS * 1000)
        dfuc_abort();
}

uint32_t tud_dfu_get_timeout_cb(uint8_t alt, uint8_t state)
{
    (void)alt; (void)state;
    return 0;  // blocks are handled before the next request is answered
}

void tud_dfu_download_cb(uint8_t alt, uint16_t block_num, uint8_t const *data, uint16_t length)
{
    last_request = esp_timer_get_time();
    uint8_t st = dfuc_download(alt, block_num, data, length);
    if (st != DFUC_OK) last_failed = true;
    tud_dfu_finish_flashing(st);
}

void tud_dfu_manifest_cb(uint8_t alt)
{
    last_request = esp_timer_get_time();
    uint8_t st = dfuc_manifest(alt);
    last_failed = (st != DFUC_OK);  // a completed download clears an earlier failure
    tud_dfu_finish_flashing(st);
}

uint16_t tud_dfu_upload_cb(uint8_t alt, uint16_t block_num, uint8_t *data, uint16_t length)
{
    last_request = esp_timer_get_time();
    return dfuc_upload(alt, block_num, data, length);
}

void tud_dfu_abort_cb(uint8_t alt) { (void)alt; dfuc_abort(); }
void tud_dfu_detach_cb(void) { dfuc_abort(); }
#endif
