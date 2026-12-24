// SPDX-License-Identifier: MIT OR Apache-2.0
// Host tests: image check, load sequence, CRC/store format, DFU session logic.
// usage: test_core [real.bin ...]   (real images must pass slg_validate)
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/dfu_core.h"
#include "../src/slg47910.h"
#include "../src/store.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static uint8_t good[SLG_IMAGE_SIZE];
static void make_good(void)
{
    memset(good, 0, sizeof good);
    memcpy(good + SLG_PREAMBLE_LEN, "\xAA\x22\xFF\x11", 4);
    for (size_t i = SLG_HEAD_LEN; i < SLG_IMAGE_SIZE - SLG_TRAILER_LEN; i++) good[i] = (uint8_t)(i * 7 + 3);
}

// --- fake port: records the sequence ---
static char log_[256]; static int logn;
#ifdef SLG_LEGACY_LOAD
static size_t sent; static uint8_t sent_buf[SLG_IMAGE_SIZE + 16];
static int nwrites; static bool fail_spi;
#endif
static void lg(const char *s) { logn += snprintf(log_ + logn, sizeof log_ - logn, "%s", s); }
#ifdef SLG_LEGACY_LOAD
static void f_pins(bool e, bool p, bool s) { char b[8]; snprintf(b, sizeof b, "%d%d%d,", e, p, s); lg(b); }
static void f_delay(uint32_t us) { char b[16]; snprintf(b, sizeof b, "d%u,", (unsigned)(us / 1000)); lg(b); }
static bool f_begin(void) { lg("B,"); return true; }
static bool f_write(const uint8_t *d, size_t n) { lg("W,"); nwrites++; if (fail_spi) return false; memcpy(sent_buf + sent, d, n); sent += n; return true; }
static void f_end(void) { lg("E,"); }
#endif
#ifdef SLG_LEGACY_LOAD
static const slg_port_t port = {f_pins, f_delay, f_begin, f_write, f_end, NULL};
#endif

// --- fake bit-bang port for the common sequence: models CONFIG (LOW after reset until the stream is complete) ---
static uint32_t clock_us; static int cfg_mode;   // 0 normal, 1 never LOW, 2 never HIGH
static bool in_reset, pwr, en; static size_t bits; static uint8_t bb_buf[SLG_IMAGE_SIZE + 64];
static bool cfg;                                  // CONFIG level
static bool released;
static void b_log(const char *s) { lg(s); }
static void b_drive(slg_pin_t p, bool v)
{
    static const char *n[] = {"SS", "SCK", "MOSI", "EN", "PWR"};
    char b[16]; snprintf(b, sizeof b, "%s%d,", n[p], v); b_log(b);
    if (p == SLG_PIN_EN) en = v;
    if (p == SLG_PIN_PWR) pwr = v;
    if (!en || !pwr) { cfg = true; in_reset = true; }   // design running: CONFIG HIGH until reset
    if (en && pwr && in_reset) { in_reset = false; cfg = cfg_mode == 1; }   // after the rise CONFIG is driven LOW
}
static void b_cfg_in(void) { b_log("CI,"); cfg = true; }
static bool b_cfg_level(void) { clock_us++; return cfg; }
static void b_clock(bool m) { if (bits / 8 < sizeof bb_buf) { bb_buf[bits / 8] = (uint8_t)((bb_buf[bits / 8] << 1) | m); } bits++; clock_us += 3;
    if (bits == (size_t)SLG_IMAGE_SIZE * 8 && cfg_mode != 2) cfg = true; }
static void b_release(void) { b_log("REL,"); released = true; }
static void b_delay(uint32_t us) { char b[16]; snprintf(b, sizeof b, "d%u,", (unsigned)us); b_log(b); clock_us += us; }
static uint32_t b_now(void) { return clock_us; }
static const slg_bb_port_t bbp = {b_drive, b_cfg_in, b_cfg_level, b_clock, b_release, b_delay, b_now};
static const slg_port_t bport = {NULL, NULL, NULL, NULL, NULL, &bbp};

static void test_validate(void)
{
    make_good();
    CHECK(slg_validate(good, sizeof good) == SLG_OK);
    CHECK(slg_validate(good, sizeof good - 1) == SLG_ERR_SIZE);
    uint8_t b[SLG_IMAGE_SIZE];
    memcpy(b, good, sizeof b); b[10] = 1;  CHECK(slg_validate(b, sizeof b) == SLG_ERR_PREAMBLE);
    memcpy(b, good, sizeof b); b[1281] ^= 1; CHECK(slg_validate(b, sizeof b) == SLG_ERR_SYNC);
    memcpy(b, good, sizeof b); b[sizeof b - 1] = 1; CHECK(slg_validate(b, sizeof b) == SLG_ERR_TRAILER);
    CHECK(slg_check_head(good, 100) == SLG_OK);
    CHECK(slg_check_head(b, 0) == SLG_OK);
}

static void test_sequence(void)
{
    make_good();
#ifdef SLG_LEGACY_LOAD
    logn = 0; log_[0] = 0; sent = 0; nwrites = 0; fail_spi = false;
    CHECK(slg_configure(&port, good, sizeof good));
    CHECK(strcmp(log_, "000,d100,110,d100,000,d100,110,d100,111,d2,110,B,W,111,E,d100,") == 0);
    CHECK(nwrites == 1 && sent == SLG_IMAGE_SIZE && memcmp(sent_buf, good, sent) == 0);
    logn = 0; log_[0] = 0; good[0] = 5;
    CHECK(!slg_configure(&port, good, sizeof good) && log_[0] == 0);
    good[0] = 0; fail_spi = true;
    CHECK(!slg_configure(&port, good, sizeof good));
    fail_spi = false;
    return;
#endif
    // common sequence, as proven on both boards
    for (size_t i = SLG_HEAD_LEN; i < 3000; i++) good[i] = (uint8_t)(i * 5 + 1);
    logn = 0; log_[0] = 0; bits = 0; cfg_mode = 0; in_reset = false; en = pwr = true; cfg = true; released = false; memset(bb_buf, 0, sizeof bb_buf);
    CHECK(slg_configure(&bport, good, sizeof good));
    CHECK(strncmp(log_, "CI,SS0,SCK0,MOSI0,PWR0,d20000,EN0,d300000,EN1,PWR1,d3000,SS1,d3,SS0,d25,SS1,REL,d1000,", 200) == 0);
    CHECK(bits == (size_t)SLG_IMAGE_SIZE * 8 && memcmp(bb_buf, good, SLG_IMAGE_SIZE) == 0);   // MSB first, every byte
    CHECK(released && slg_last_info()->err == SLG_E_OK && slg_last_info()->extra_clocks == 0 && slg_last_info()->config_high);
    // a second load without power removal runs the same sequence
    logn = 0; log_[0] = 0; bits = 0; memset(bb_buf, 0, sizeof bb_buf);
    CHECK(slg_configure(&bport, good, sizeof good) && bits == (size_t)SLG_IMAGE_SIZE * 8 && memcmp(bb_buf, good, SLG_IMAGE_SIZE) == 0);
    // CONFIG never LOW: error, pins released, nothing streamed
    logn = 0; log_[0] = 0; bits = 0; cfg_mode = 1; released = false;
    CHECK(!slg_configure(&bport, good, sizeof good) && slg_last_info()->err == SLG_E_CONFIG_NEVER_LOW && released && bits == 0);
    // CONFIG never HIGH: extra clocks until the 10 ms limit, error, SS high, released
    logn = 0; log_[0] = 0; bits = 0; cfg_mode = 2; released = false;
    CHECK(!slg_configure(&bport, good, sizeof good) && slg_last_info()->err == SLG_E_CONFIG_NEVER_HIGH && released && slg_last_info()->extra_clocks > 0);
    cfg_mode = 0;
    // bad image / no port: nothing touches the port
    logn = 0; log_[0] = 0; good[0] = 5;
    CHECK(!slg_configure(&bport, good, sizeof good) && log_[0] == 0 && slg_last_info()->err == SLG_E_IMAGE);
    good[0] = 0;
    CHECK(!slg_configure(NULL, good, sizeof good) && slg_last_info()->err == SLG_E_NO_PORT);
}

static void test_store(void)
{
    CHECK(store_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u);
    make_good();
    store_header_t h = store_make_header(good, sizeof good);
    CHECK(store_header_ok(&h, good, SLG_IMAGE_SIZE));
    good[2000] ^= 0x10; CHECK(!store_header_ok(&h, good, SLG_IMAGE_SIZE)); good[2000] ^= 0x10;
    h.magic ^= 1; CHECK(!store_header_ok(&h, good, SLG_IMAGE_SIZE));
    store_header_t blank; memset(&blank, 0xFF, sizeof blank); CHECK(!store_header_ok(&blank, good, SLG_IMAGE_SIZE));
}

// --- fake DFU backend ---
static int n_conf, n_store, store_rc; static bool conf_ok; static uint8_t flashcopy[SLG_IMAGE_SIZE]; static bool have;
static bool o_conf(const uint8_t *i) { (void)i; n_conf++; return conf_ok; }
static int o_store(const uint8_t *i) { n_store++; if (store_rc == 0) { memcpy(flashcopy, i, SLG_IMAGE_SIZE); have = true; } return store_rc; }
static const uint8_t *o_stored(void) { return have ? flashcopy : NULL; }
static const dfuc_ops_t ops = {o_conf, o_store, o_stored};

static uint8_t send(uint8_t alt, const uint8_t *d, size_t n, size_t blk, bool *manifest_err)
{
    uint8_t st = DFUC_OK; uint16_t b = 0;
    for (size_t off = 0; off < n && st == DFUC_OK; off += blk, b++) {
        size_t l = n - off < blk ? n - off : blk;
        st = dfuc_download(alt, b, d + off, (uint16_t)l);
    }
    if (st == DFUC_OK) { st = dfuc_manifest(alt); if (manifest_err && st) *manifest_err = true; }
    return st;
}

static void test_dfu(void)
{
    make_good(); dfuc_init(&ops); conf_ok = true; store_rc = 0; n_conf = n_store = 0; have = false;
    // CRAM: configure, no store
    CHECK(send(DFU_ALT_CRAM, good, sizeof good, 4096, NULL) == DFUC_OK);
    CHECK(n_conf == 1 && n_store == 0 && !dfuc_active());
    // Flash, different block size
    CHECK(send(DFU_ALT_FLASH, good, sizeof good, 1000, NULL) == DFUC_OK);
    CHECK(n_conf == 2 && n_store == 1);
    // upload equals input, exactly SLG_IMAGE_SIZE
    uint8_t out[SLG_IMAGE_SIZE + 4096]; size_t tot = 0; uint16_t n, b = 0;
    do { n = dfuc_upload(DFU_ALT_FLASH, b++, out + tot, 4096); tot += n; } while (n == 4096);
    CHECK(tot == SLG_IMAGE_SIZE && memcmp(out, good, tot) == 0);
    CHECK(dfuc_upload(DFU_ALT_CRAM, 0, out, 4096) == 0);
    // bad preamble rejected on the first block, nothing stored or loaded
    uint8_t bad[SLG_IMAGE_SIZE]; memcpy(bad, good, sizeof bad); bad[100] = 1;
    n_conf = n_store = 0;
    CHECK(send(DFU_ALT_FLASH, bad, sizeof bad, 4096, NULL) == DFUC_ERR_FILE);
    memcpy(bad, good, sizeof bad); bad[1283] = 0;
    CHECK(send(DFU_ALT_CRAM, bad, sizeof bad, 4096, NULL) == DFUC_ERR_FILE);
    memcpy(bad, good, sizeof bad); bad[SLG_IMAGE_SIZE - 3] = 9;   // trailer
    CHECK(send(DFU_ALT_CRAM, bad, sizeof bad, 4096, NULL) == DFUC_ERR_FILE);
    CHECK(n_conf == 0 && n_store == 0);
    // too long, too short (manifest error)
    uint8_t big[SLG_IMAGE_SIZE + 100]; memcpy(big, good, sizeof good); memset(big + sizeof good, 0, 100);
    CHECK(send(DFU_ALT_CRAM, big, sizeof big, 4096, NULL) == DFUC_ERR_FILE);
    bool me = false;
    CHECK(send(DFU_ALT_CRAM, good, SLG_IMAGE_SIZE - 10, 4096, &me) == DFUC_ERR_FILE && me);
    CHECK(send(DFU_ALT_CRAM, good, 5, 4096, &me) == DFUC_ERR_FILE);   // tiny
    CHECK(n_conf == 0 && n_store == 0);
    // wrong alt, mid-session block without start
    CHECK(dfuc_download(5, 0, good, 10) == DFUC_ERR_TARGET);
    CHECK(dfuc_download(DFU_ALT_CRAM, 3, good, 10) == DFUC_ERR_FILE);
    // flash failures map
    store_rc = 1; CHECK(send(DFU_ALT_FLASH, good, sizeof good, 4096, NULL) == DFUC_ERR_ERASE);
    store_rc = 2; CHECK(send(DFU_ALT_FLASH, good, sizeof good, 4096, NULL) == DFUC_ERR_WRITE);
    store_rc = 3; CHECK(send(DFU_ALT_FLASH, good, sizeof good, 4096, NULL) == DFUC_ERR_VERIFY);
    store_rc = 0; conf_ok = false;
    CHECK(send(DFU_ALT_CRAM, good, sizeof good, 4096, NULL) == DFUC_ERR_FIRMWARE);
    // abort resets
    dfuc_download(DFU_ALT_CRAM, 0, good, 4096); CHECK(dfuc_active()); dfuc_abort(); CHECK(!dfuc_active());
    have = false; CHECK(dfuc_upload(DFU_ALT_FLASH, 0, out, 4096) == 0);
}

int main(int argc, char **argv)
{
    test_validate(); test_sequence(); test_store(); test_dfu();
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb"); if (!f) { printf("cannot open %s\n", argv[i]); fails++; continue; }
        static uint8_t buf[100000]; size_t n = fread(buf, 1, sizeof buf, f); fclose(f);
        int ok = slg_validate(buf, n) == SLG_OK; printf("%s %s\n", ok ? "valid  " : "INVALID", argv[i]); fails += !ok;
    }
    printf(fails ? "%d FAILED\n" : "all tests passed\n", fails);
    return fails != 0;
}
