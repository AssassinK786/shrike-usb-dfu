// SPDX-License-Identifier: MIT OR Apache-2.0
// SLG47910 (ForgeFPGA) SPI configuration image check and load sequence.
// No SDK includes: the board is reached through slg_port_t.
#ifndef SLG47910_H
#define SLG47910_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SLG_PREAMBLE_LEN 1280u
#define SLG_SYNC_LEN     4u
#define SLG_TRAILER_LEN  32u
#define SLG_IMAGE_SIZE   46408u  // 1280 + 4 + 4*(9 + 11*1024) + 32
#define SLG_HEAD_LEN     (SLG_PREAMBLE_LEN + SLG_SYNC_LEN)

typedef enum { SLG_OK = 0, SLG_ERR_SIZE, SLG_ERR_PREAMBLE, SLG_ERR_SYNC, SLG_ERR_TRAILER } slg_check_t;

// Checks the first min(len, SLG_HEAD_LEN) bytes of an image (preamble zeros, sync word).
slg_check_t slg_check_head(const uint8_t *d, size_t len);
// Full check: size, head, trailer.
slg_check_t slg_validate(const uint8_t *img, size_t len);

// Pins the loader drives. CONFIG is the SPI_SO pad (FPGA GPIO6): the loader only ever reads it.
typedef enum { SLG_PIN_SS, SLG_PIN_SCK, SLG_PIN_MOSI, SLG_PIN_EN, SLG_PIN_PWR } slg_pin_t;

// Port for the common load sequence: plain GPIO bit-bang, no SPI peripheral. Ports must not enable a pull on the
// CONFIG pad (an internal pull-up there made the reset fail on the Shrike-Fi).
typedef struct {
    void (*drive)(slg_pin_t pin, bool level);  // make the pin an output at `level` (latch the level before enabling the driver)
    void (*config_input)(void);                // CONFIG pad: plain input, no pull
    bool (*config_level)(void);                // CONFIG pad level
    void (*clock_bit)(bool mosi);              // MOSI=mosi, SCK high, SCK low (mode 0); the port owns the bit timing (~0.3-1 MHz)
    void (*release)(void);                     // SS, SCK, MOSI and the CONFIG pad back to floating inputs (the design owns them)
    void (*delay_us)(uint32_t us);
    uint32_t (*now_us)(void);
} slg_bb_port_t;

typedef struct {
    // Legacy SPI-peripheral sequence, only used when built with -DSLG_LEGACY_LOAD (comparison; known to start a design
    // only on the first load after power-up). May be NULL otherwise.
    void (*set_pins)(bool en, bool pwr, bool ss);  // drive the three control pins
    void (*delay_us)(uint32_t us);
    bool (*spi_begin)(void);                       // SPI mode 0, SLG_SPI_HZ, SS stays a GPIO
    bool (*spi_write)(const uint8_t *d, size_t n);
    void (*spi_end)(void);                         // release the shared pins
    const slg_bb_port_t *bb;                       // common sequence (required unless SLG_LEGACY_LOAD)
} slg_port_t;

typedef enum {
    SLG_E_OK = 0,
    SLG_E_IMAGE,              // image failed slg_validate, port untouched
    SLG_E_NO_PORT,            // port has no bit-bang ops
    SLG_E_CONFIG_NEVER_LOW,   // CONFIG did not go LOW within 5 ms after PWR/EN were raised (chip not reset)
    SLG_E_CONFIG_NEVER_HIGH,  // CONFIG still LOW ~10 ms after the last bitstream bit (load not accepted)
    SLG_E_PORT                // legacy path: SPI error
} slg_err_t;

typedef struct {
    slg_err_t err;
    int config_low_us;        // us from PWR/EN high until CONFIG LOW (-1 = never)
    int extra_clocks;         // clocks after the last bit until CONFIG HIGH
    bool config_high;         // CONFIG level after the stream (incl. extra clocks)
} slg_info_t;

#define SLG_SPI_HZ 1600000u   // legacy path only
// Common load sequence (Renesas ForgeFPGA Configuration Guide, Fig. 26, after a PWR/EN reset):
//   pins SS/SCK/MOSI low, PWR low, 20 ms, EN low, 300 ms; EN, PWR high; wait CONFIG LOW (5 ms); 3 ms; SS high 3 us, low;
//   stream MSB first, mode 0; clock zeros until CONFIG HIGH (10 ms); SS high; pins released.
// Works for a first load and for any later load without removing power. Returns false on a bad image, a port without
// bit-bang ops, or if CONFIG never goes LOW or never goes HIGH (see slg_last_info()). The pins are always released.
// The only bytes sent are the image's (plus zero clocks while waiting for CONFIG).
bool slg_configure(const slg_port_t *p, const uint8_t *img, size_t len);
const slg_info_t *slg_last_info(void);
#endif
