// SPDX-License-Identifier: MIT OR Apache-2.0
//
// TinyUSB settings: a full-speed device with two serial ports and DFU (from zapta/pico2-ice-usb-dfu).

#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#define CFG_TUD_ENABLED         1
#define CFG_TUD_MAX_SPEED       OPT_MODE_FULL_SPEED
#define CFG_TUD_ENDPOINT0_SIZE  64

#define CFG_TUD_CDC             2
#define CFG_TUD_DFU             1
#define CFG_TUD_MSC             0
#define CFG_TUD_HID             0
#define CFG_TUD_MIDI            0
#define CFG_TUD_VENDOR          0

// Serial ports: buffers between USB and the bridge code.
#define CFG_TUD_CDC_EP_BUFSIZE  64
#define CFG_TUD_CDC_RX_BUFSIZE  512
#define CFG_TUD_CDC_TX_BUFSIZE  2048

// DFU: the most data one DNLOAD or UPLOAD request carries. One flash
// sector, so a block is erased once and written in full.
#define CFG_TUD_DFU_XFER_BUFSIZE 4096

#endif
