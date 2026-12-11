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

typedef struct {
    void (*set_pins)(bool en, bool pwr, bool ss);  // drive the three control pins
    void (*delay_us)(uint32_t us);
    bool (*spi_begin)(void);                       // SPI mode 0, SLG_SPI_HZ, SS stays a GPIO
    bool (*spi_write)(const uint8_t *d, size_t n);
    void (*spi_end)(void);                         // release the shared pins
} slg_port_t;

#define SLG_SPI_HZ 1600000u
// Resets the FPGA and streams the (validated) image. Returns false on a bad
// image or a port error. The only bytes sent are the image's.
bool slg_configure(const slg_port_t *p, const uint8_t *img, size_t len);
#endif
