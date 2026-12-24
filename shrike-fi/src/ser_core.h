// SPDX-License-Identifier: MIT OR Apache-2.0
// Framed binary loader protocol over a byte stream (Shrike-Fi, UART0 / CH9102). No SDK includes: host-testable.
//
// Frame (both directions), all integers little endian:
//   sync[4] = A5 5A 46 49 | cmd u8 | seq u8 | len u16 | payload[len] | crc32 u32 (zlib CRC-32 of cmd..payload)
// Reply: cmd|0x80 (same seq) = OK, or 0xFF = NAK with payload {err u8, cmd u8, extra u32}.
// Bytes outside frames (boot/ESP log text) are skipped by the sync search; the firmware also silences its log.
#ifndef SER_CORE_H
#define SER_CORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SER_PROTO_VERSION 1
#define SER_MAX_PAYLOAD   1032u   // DATA: 4 byte offset + up to 1024 bytes
#define SER_BAUD_DEFAULT  115200u
#define SER_BAUD_IDLE_MS  5000u   // non-default baud reverts after this long without a valid frame
#define SER_OFF_DEFAULT_MS 3000u  // FPGA power-off time before a (re)load; SETOFF changes it until reboot
#define SER_FRAME_GAP_MS  100u    // partial frame discarded after this much silence

enum { SER_PING = 0x01, SER_INFO = 0x02, SER_SETBAUD = 0x03, SER_SETOFF = 0x04, SER_PROBE = 0x05, SER_BEGIN = 0x10, SER_DATA = 0x11, SER_END = 0x12,
       SER_BOOT_STORE = 0x20, SER_ERASE = 0x30, SER_OK_BIT = 0x80, SER_NAK = 0xFF };
enum { SER_E_CRC = 1, SER_E_CMD = 2, SER_E_STATE = 3, SER_E_ARG = 4, SER_E_IMGCRC = 5, SER_E_CONFIG = 6, SER_E_STORE = 7,
       SER_E_NOSTORE = 8 };
enum { SER_TGT_CRAM = 0, SER_TGT_STORE = 1 };

typedef struct {
    void (*tx)(const uint8_t *d, size_t n);       // blocking write
    void (*set_baud)(uint32_t baud);              // drain TX, then change
    void (*power_off)(uint32_t ms);               // FPGA EN/PWR low for ms (also clears the configured flag)
    bool (*configure)(const uint8_t *img);        // power-cycle load (fpga_configure)
    int (*store_put)(const uint8_t *img, size_t n);   // 0 ok
    const uint8_t *(*store_get)(void);            // validated image or NULL
    int (*store_erase)(void);                     // 0 ok
    bool (*is_configured)(void);
    uint32_t image_size;                          // the only accepted image length
    const char *version;                          // <= 24 chars
    int (*probe)(uint8_t *raw);                   // optional: H2 register write/readback over SPI; 1 = design answers, raw = readback
} ser_ops_t;

void ser_init(const ser_ops_t *ops, uint8_t *imgbuf);   // imgbuf: image_size bytes
void ser_feed(const uint8_t *d, size_t n, uint32_t now_ms);
void ser_note_boot(bool configured);                      // result of the boot-time load from the store
void ser_tick(uint32_t now_ms);                          // call at >= 10 Hz
uint32_t ser_crc32(const uint8_t *d, size_t n);
#endif
