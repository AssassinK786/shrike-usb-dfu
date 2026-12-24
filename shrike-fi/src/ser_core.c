// SPDX-License-Identifier: MIT OR Apache-2.0
#include <string.h>
#include "ser_core.h"

static const uint8_t SYNC[4] = {0xA5, 0x5A, 0x46, 0x49};
static const ser_ops_t *ops;
static uint8_t *img;
enum { S_SYNC, S_HDR, S_BODY };
static int pst, spos;
static uint8_t hdr[4], body[SER_MAX_PAYLOAD + 4];
static uint32_t body_need, last_rx_ms, last_valid_ms, cur_baud = SER_BAUD_DEFAULT;
static uint8_t cmd, seq;
static uint32_t off_ms = SER_OFF_DEFAULT_MS, now_ms, cfg_count;
static uint8_t cfg_state;   // 0 never, 1 last configure ok, 2 last configure failed
static bool cfg_run;        // software flag: set by a successful configure, cleared by power_off
static bool configure_img(const uint8_t *im)
{
    ops->power_off(off_ms); cfg_run = false;
    bool r = ops->configure(im);
    cfg_count++; cfg_state = r ? 1 : 2; cfg_run = r;
    return r;
}
// transfer state
enum { T_IDLE, T_RECV, T_DONE };
static int tstate;
static uint8_t ttarget;
static uint32_t tlen, tcrc, trecv, done_err;

uint32_t ser_crc32(const uint8_t *d, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) { c ^= *d++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); }
    return ~c;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint32_t get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static void reply(uint8_t c, const uint8_t *pl, uint16_t n)
{
    static uint8_t f[4 + 4 + SER_MAX_PAYLOAD + 4];
    memcpy(f, SYNC, 4);
    f[4] = c; f[5] = seq; f[6] = n; f[7] = n >> 8;
    if (n) memcpy(f + 8, pl, n);
    put32(f + 8 + n, ser_crc32(f + 4, 4 + n));
    ops->tx(f, 12u + n);
}
static void nak(uint8_t err, uint32_t extra)
{
    uint8_t p[6] = {err, cmd};
    put32(p + 2, extra);
    reply(SER_NAK, p, 6);
}
static void ok(const uint8_t *pl, uint16_t n) { reply(cmd | SER_OK_BIT, pl, n); }

static void do_end(void)
{
    if (tstate == T_DONE) { done_err ? nak((uint8_t)done_err, 0) : ok(NULL, 0); return; }   // repeated END (lost reply)
    if (tstate != T_RECV) { nak(SER_E_STATE, 0); return; }
    if (trecv != tlen) { nak(SER_E_ARG, trecv); return; }
    if (ser_crc32(img, tlen) != tcrc) { tstate = T_IDLE; nak(SER_E_IMGCRC, 0); return; }
    uint32_t err = 0;
    if (ttarget == SER_TGT_CRAM) {
        if (!configure_img(img)) err = SER_E_CONFIG;
    } else if (ops->store_put(img, tlen)) err = SER_E_STORE;
    tstate = T_DONE; done_err = err;
    err ? nak((uint8_t)err, 0) : ok(NULL, 0);
}

static void handle(const uint8_t *p, uint16_t n)
{
    switch (cmd) {
    case SER_PING: ok(p, n); break;
    case SER_INFO: {
        uint8_t r[64] = {0};
        const uint8_t *s = ops->store_get();
        r[0] = SER_PROTO_VERSION; r[1] = cfg_run; r[2] = s != NULL; r[3] = tstate;
        put32(r + 4, ops->image_size); put32(r + 8, s ? ser_crc32(s, ops->image_size) : 0);
        put32(r + 12, cur_baud); put32(r + 16, SER_MAX_PAYLOAD - 8);
        strncpy((char *)r + 20, ops->version, 24);
        put32(r + 44, now_ms); put32(r + 48, cfg_count); r[52] = cfg_state; r[53] = ops->is_configured();
        put32(r + 54, off_ms);
        ok(r, 58);
        break; }
    case SER_SETBAUD:
        if (n != 4) { nak(SER_E_ARG, 0); break; }
        { uint32_t b = get32(p);
          if (b < 9600 || b > 2000000) { nak(SER_E_ARG, 0); break; }
          ok(p, 4); cur_baud = b; ops->set_baud(b); }
        break;
    case SER_SETOFF:
        if (n != 4 || get32(p) < 50 || get32(p) > 20000) { nak(SER_E_ARG, 0); break; }
        off_ms = get32(p); ok(p, 4);
        break;
    case SER_PROBE: {
        uint8_t raw = 0;
        if (!ops->probe) { nak(SER_E_CMD, cmd); break; }
        uint8_t r[2]; r[0] = (uint8_t)ops->probe(&raw); r[1] = raw; ok(r, 2);
        break; }
    case SER_BEGIN:
        if (n != 9 || p[0] > SER_TGT_STORE || get32(p + 1) != ops->image_size) { nak(SER_E_ARG, ops->image_size); break; }
        ttarget = p[0]; tlen = ops->image_size; tcrc = get32(p + 5); trecv = 0; tstate = T_RECV;
        ok(NULL, 0);
        break;
    case SER_DATA: {
        if (tstate != T_RECV) { nak(SER_E_STATE, 0); break; }
        if (n < 5) { nak(SER_E_ARG, trecv); break; }
        uint32_t off = get32(p), k = n - 4u;
        if (off + k > tlen || off > trecv) { nak(SER_E_ARG, trecv); break; }
        if (off + k > trecv) { memcpy(img + off, p + 4, k); trecv = off + k; }   // else: duplicate (lost ACK), keep first copy
        uint8_t r[4]; put32(r, trecv); ok(r, 4);
        break; }
    case SER_END: do_end(); break;
    case SER_BOOT_STORE: {
        const uint8_t *s = ops->store_get();
        if (!s) { nak(SER_E_NOSTORE, 0); break; }
        configure_img(s) ? ok(NULL, 0) : nak(SER_E_CONFIG, 0);
        break; }
    case SER_ERASE:
        tstate = T_IDLE;
        ops->store_erase() ? nak(SER_E_STORE, 0) : ok(NULL, 0);
        break;
    default: nak(SER_E_CMD, cmd);
    }
}

void ser_note_boot(bool c) { cfg_count++; cfg_state = c ? 1 : 2; cfg_run = c; }

void ser_init(const ser_ops_t *o, uint8_t *buf) { ops = o; img = buf; off_ms = SER_OFF_DEFAULT_MS; cfg_run = false; cfg_count = 0; cfg_state = 0; pst = S_SYNC; spos = 0; tstate = T_IDLE; cur_baud = SER_BAUD_DEFAULT; }

void ser_feed(const uint8_t *d, size_t n, uint32_t now)
{
    now_ms = now;
    if (n) last_rx_ms = now;
    for (size_t i = 0; i < n; i++) {
        uint8_t b = d[i];
        switch (pst) {
        case S_SYNC:
            if (b == SYNC[spos]) { if (++spos == 4) { pst = S_HDR; spos = 0; } }
            else spos = (b == SYNC[0]) ? 1 : 0;
            break;
        case S_HDR:
            hdr[spos++] = b;
            if (spos == 4) {
                uint16_t len = hdr[2] | hdr[3] << 8;
                if (len > SER_MAX_PAYLOAD) { pst = S_SYNC; spos = 0; break; }
                body_need = len + 4u; pst = S_BODY; spos = 0;
            }
            break;
        case S_BODY:
            body[spos++] = b;
            if ((uint32_t)spos == body_need) {
                uint16_t len = hdr[2] | hdr[3] << 8;
                uint8_t tmp[4 + SER_MAX_PAYLOAD];
                memcpy(tmp, hdr, 4); memcpy(tmp + 4, body, len);
                cmd = hdr[0]; seq = hdr[1];
                pst = S_SYNC; spos = 0;
                if (ser_crc32(tmp, 4u + len) != get32(body + len)) nak(SER_E_CRC, 0);
                else { last_valid_ms = now; handle(body, len); last_valid_ms = now; }
            }
            break;
        }
    }
}

void ser_tick(uint32_t now)
{
    now_ms = now;
    if (pst != S_SYNC && now - last_rx_ms > SER_FRAME_GAP_MS) { pst = S_SYNC; spos = 0; }   // truncated frame
    if (cur_baud != SER_BAUD_DEFAULT && now - last_valid_ms > SER_BAUD_IDLE_MS) { cur_baud = SER_BAUD_DEFAULT; ops->set_baud(cur_baud); }
}
