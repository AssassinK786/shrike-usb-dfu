// SPDX-License-Identifier: MIT OR Apache-2.0
#include "slg47910.h"

static const uint8_t SYNC[SLG_SYNC_LEN] = {0xAA, 0x22, 0xFF, 0x11};

slg_check_t slg_check_head(const uint8_t *d, size_t len)
{
    for (size_t i = 0; i < len && i < SLG_PREAMBLE_LEN; i++)
        if (d[i] != 0) return SLG_ERR_PREAMBLE;
    for (size_t i = SLG_PREAMBLE_LEN; i < len && i < SLG_HEAD_LEN; i++)
        if (d[i] != SYNC[i - SLG_PREAMBLE_LEN]) return SLG_ERR_SYNC;
    return SLG_OK;
}

slg_check_t slg_validate(const uint8_t *img, size_t len)
{
    if (len != SLG_IMAGE_SIZE) return SLG_ERR_SIZE;
    slg_check_t r = slg_check_head(img, len);
    if (r != SLG_OK) return r;
    for (size_t i = len - SLG_TRAILER_LEN; i < len; i++)
        if (img[i] != 0) return SLG_ERR_TRAILER;
    return SLG_OK;
}

#ifndef SLG_OFF_US
#define SLG_OFF_US 100000
#endif
#ifndef SLG_RESETS
#define SLG_RESETS 2
#endif
#ifndef SLG_SETTLE_US  // bench: time with EN/PWR high and SS low before the SS pulse (MicroPython 100 ms, ShrikeFlash 500+ ms)
#define SLG_SETTLE_US 100000
#endif
volatile unsigned slg_off_ms_rt;  // bench (OFF_RT builds): runtime EN/PWR-low time in ms (0 = default), set via CDC0 baud 10000+ms
volatile unsigned slg_variant;  // bench (COUNTER_PROBE builds): 1 SPI pins driven during power-up, 2 reset twice,
                                // 4 vendor-style pin state afterwards, 8 +500 ms with SS low (ShrikeFlash),
                                // 16 SPI frames after the image (stage5 style), 32 off time 500 ms, 64 on time 500 ms, 128 single reset (legacy)
bool slg_configure(const slg_port_t *p, const uint8_t *img, size_t len)
{
    if (slg_validate(img, len) != SLG_OK) return false;
    unsigned off_us = SLG_OFF_US, settle_us = SLG_SETTLE_US;
    int resets = SLG_RESETS;
#ifdef OFF_RT
    if (slg_off_ms_rt) off_us = slg_off_ms_rt * 1000u;
#endif
#ifdef COUNTER_PROBE
    unsigned v = slg_variant;
    if (v & 1) p->spi_begin();
    if (v & 2) resets = 2;
    if (v & 128) resets = 1;  // legacy single power cycle
    if (v & 32) off_us = 500000;
    if (v & 64) settle_us = 500000;
#endif
    // Power-cycle the FPGA SLG_RESETS times (default 2, as ShrikeFlash does: reset() in the sketch and again inside flash()).
    // A single cycle leaves the fabric dead on 2 of 3 loads on this board, see NOTES_startup.md.
    for (int r = 0; r < resets; r++) {
        p->set_pins(false, false, false);  // SS, EN, PWR low
        p->delay_us(off_us);
        p->set_pins(true, true, false);    // EN, PWR high
        p->delay_us(settle_us);
    }
#ifdef COUNTER_PROBE
    if (v & 8) p->delay_us(500000);
#endif
    p->set_pins(true, true, true);     // SS pulse
    p->delay_us(2000);
    p->set_pins(true, true, false);
    bool ok = p->spi_begin() && p->spi_write(img, len);
#ifdef EXTRA_CLOCKS
    { static const uint8_t z[256]; for (int i = 0; ok && i < EXTRA_CLOCKS / 256; i++) ok = p->spi_write(z, sizeof z); }
#endif
    p->set_pins(true, true, true);
#ifdef COUNTER_PROBE
    if (slg_variant & 16) {  // like the stage5 firmware: SPI frames (SS low, 65 bytes, SS high) right after the image
        static uint8_t fr[65];
        for (int i = 0; ok && i < 200; i++) {
            p->delay_us(1000);
            p->set_pins(true, true, false);
            fr[0] = 'E'; for (int j = 1; j < 65; j++) fr[j] = (uint8_t)(i + j);
            ok = p->spi_write(fr, sizeof fr);
            p->set_pins(true, true, true);
        }
    }
#endif
    p->spi_end();
    p->delay_us(100000);
    return ok;
}
