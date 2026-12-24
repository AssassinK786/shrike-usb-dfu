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

static slg_info_t info;
const slg_info_t *slg_last_info(void) { return &info; }

// Timings (us). PWR goes low first, EN 20 ms later, both stay low 300 ms: proven on the Shrike-Lite and Shrike-Fi
// (the Fi failed its second load with EN+PWR low together for 100 ms).
#define T_PWR_TO_EN_US   20000u
#define T_RESET_LOW_US   300000u
#define T_CONFIG_LOW_US  5000u    // CONFIG must go LOW this soon after the rise (observed: 1-2 us)
#define T_BEFORE_SS_US   3000u    // Fig. 26: wait 3 ms
#define T_SS_HIGH_US     3u       // TS_SSN_H typ 3 us
#define T_SETTLE_US      25u
#define T_CONFIG_HIGH_US 10000u   // postamble limit
#define T_END_US         1000u

static bool wait_config(const slg_bb_port_t *b, bool level, uint32_t limit_us, int *waited_us)
{
    uint32_t t0 = b->now_us();
    for (;;) {
        uint32_t d = b->now_us() - t0;
        if (b->config_level() == level) { *waited_us = (int)d; return true; }
        if (d > limit_us) { *waited_us = -1; return false; }
    }
}

static bool slg_configure_bb(const slg_bb_port_t *b, const uint8_t *img, size_t len)
{
    info = (slg_info_t){SLG_E_OK, -1, 0, false};
    // All pins are idle (floating) when we get here; CONFIG first so the pad never gets a pull.
    b->config_input();
    b->drive(SLG_PIN_SS, false); b->drive(SLG_PIN_SCK, false); b->drive(SLG_PIN_MOSI, false);  // SS low selects configuration
    b->drive(SLG_PIN_PWR, false);
    b->delay_us(T_PWR_TO_EN_US);
    b->drive(SLG_PIN_EN, false);
    b->delay_us(T_RESET_LOW_US);
    b->drive(SLG_PIN_EN, true); b->drive(SLG_PIN_PWR, true);
    int w;
    if (!wait_config(b, false, T_CONFIG_LOW_US, &w)) {
        info.err = SLG_E_CONFIG_NEVER_LOW;
        b->release();
        return false;
    }
    info.config_low_us = w;
    b->delay_us(T_BEFORE_SS_US);
    b->drive(SLG_PIN_SS, true); b->delay_us(T_SS_HIGH_US); b->drive(SLG_PIN_SS, false);
    b->delay_us(T_SETTLE_US);
    for (size_t i = 0; i < len; i++)
        for (int k = 7; k >= 0; k--) b->clock_bit((img[i] >> k) & 1);
    // Postamble: keep clocking zeros until CONFIG reports done (HIGH).
    bool hi = b->config_level();
    uint32_t t0 = b->now_us();
    while (!hi && (uint32_t)(b->now_us() - t0) < T_CONFIG_HIGH_US) {
        for (int k = 0; k < 8; k++) b->clock_bit(false);
        info.extra_clocks += 8;
        hi = b->config_level();
    }
    info.config_high = hi;
    b->drive(SLG_PIN_SS, true);   // SS high only now (Fig. 26: when CONFIG is HIGH)
    b->release();
    b->delay_us(T_END_US);
    if (!hi) info.err = SLG_E_CONFIG_NEVER_HIGH;
    return hi;
}

volatile unsigned slg_off_ms_rt;  // bench (OFF_RT builds): runtime EN/PWR-low time in ms (0 = default), set via CDC0 baud 10000+ms
volatile unsigned slg_variant;  // bench (COUNTER_PROBE builds): 1 SPI pins driven during power-up, 2 reset twice,
                                // 4 vendor-style pin state afterwards, 8 +500 ms with SS low (ShrikeFlash),
                                // 16 SPI frames after the image (stage5 style), 32 off time 500 ms, 64 on time 500 ms, 128 single reset (legacy)

#ifdef SLG_LEGACY_LOAD
#ifndef SLG_OFF_US
#define SLG_OFF_US 100000
#endif
#ifndef SLG_RESETS
#define SLG_RESETS 2
#endif
#ifndef SLG_SETTLE_US  // bench: time with EN/PWR high and SS low before the SS pulse (MicroPython 100 ms, ShrikeFlash 500+ ms)
#define SLG_SETTLE_US 100000
#endif
static bool slg_configure_legacy(const slg_port_t *p, const uint8_t *img, size_t len)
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
#endif  // SLG_LEGACY_LOAD

bool slg_configure(const slg_port_t *p, const uint8_t *img, size_t len)
{
    if (slg_validate(img, len) != SLG_OK) { info = (slg_info_t){SLG_E_IMAGE, -1, 0, false}; return false; }
#ifdef SLG_LEGACY_LOAD
    if (!p->set_pins && p->bb) return slg_configure_bb(p->bb, img, len);   // port without legacy ops
    info = (slg_info_t){SLG_E_OK, -1, 0, false};
    bool ok = slg_configure_legacy(p, img, len);
    if (!ok) info.err = SLG_E_PORT;
    return ok;
#else
    if (!p || !p->bb) { info = (slg_info_t){SLG_E_NO_PORT, -1, 0, false}; return false; }
    return slg_configure_bb(p->bb, img, len);
#endif
}
