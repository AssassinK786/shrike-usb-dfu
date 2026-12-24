#ifndef SERIAL_DFU  // not part of the serial (CH9102) build
// SPDX-License-Identifier: MIT OR Apache-2.0
// USB descriptors for esp_tinyusb (tinyusb_desc_config_t). Adapted from shrike-usb-dfu / zapta/pico2-ice-usb-dfu
// (MIT OR Apache-2.0).
//   interfaces 0-1: serial port "FPGA UART0" (CDC ACM)
//   interfaces 2-3: serial port "FPGA UART1" (CDC ACM)
//   interface 4:    DFU, alternates "Flash" and "CRAM"
// Not ported yet: BOS / Microsoft OS 2.0 WinUSB descriptor (dfu-util on Windows needs a manually bound driver).
// Endpoint budget, ESP32-S3 OTG (6 endpoint numbers: EP0, EP1-4 bidirectional, EP5 IN only): 0x81 notify, 0x02/0x82 bulk,
// 0x83 notify, 0x04/0x84 bulk. IN endpoints: EP0 + 1..4 (5 of 6); EP5 stays free.
#include <stdio.h>
#include "dfu.h"
#include "esp_mac.h"
#include "tusb.h"
#include "usb_desc.h"

#define USB_VID 0x1209   // pid.codes TEST vid/pid: development only
#define USB_PID 0x0001
enum { ITF_UART0_CTRL = 0, ITF_UART0_DATA, ITF_UART1_CTRL, ITF_UART1_DATA, ITF_DFU, ITF_COUNT };
enum { STR_LANGID = 0, STR_MANUFACTURER, STR_PRODUCT, STR_SERIAL, STR_UART0, STR_UART1, STR_DFU_FLASH, STR_DFU_CRAM, STR_COUNT };
#define EP_UART0_NOTIFY 0x81
#define EP_UART0_OUT    0x02
#define EP_UART0_IN     0x82
#define EP_UART1_NOTIFY 0x83
#define EP_UART1_OUT    0x04
#define EP_UART1_IN     0x84
#define DFU_ATTRIBUTES (DFU_ATTR_CAN_DOWNLOAD | DFU_ATTR_CAN_UPLOAD | DFU_ATTR_MANIFESTATION_TOLERANT)
#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + 2 * TUD_CDC_DESC_LEN + TUD_DFU_DESC_LEN(DFU_ALT_COUNT))

const tusb_desc_device_t usb_device_desc = {
    .bLength = sizeof(tusb_desc_device_t), .bDescriptorType = TUSB_DESC_DEVICE, .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC, .bDeviceSubClass = MISC_SUBCLASS_COMMON, .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE, .idVendor = USB_VID, .idProduct = USB_PID, .bcdDevice = 0x0100,
    .iManufacturer = STR_MANUFACTURER, .iProduct = STR_PRODUCT, .iSerialNumber = STR_SERIAL, .bNumConfigurations = 1,
};

const uint8_t usb_fs_config_desc[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, CONFIG_TOTAL_LEN, 0x00, 500),
    TUD_CDC_DESCRIPTOR(ITF_UART0_CTRL, STR_UART0, EP_UART0_NOTIFY, 8, EP_UART0_OUT, EP_UART0_IN, CFG_TUD_CDC_EP_BUFSIZE),
    TUD_CDC_DESCRIPTOR(ITF_UART1_CTRL, STR_UART1, EP_UART1_NOTIFY, 8, EP_UART1_OUT, EP_UART1_IN, CFG_TUD_CDC_EP_BUFSIZE),
    TUD_DFU_DESCRIPTOR(ITF_DFU, DFU_ALT_COUNT, STR_DFU_FLASH, DFU_ATTRIBUTES, 1000, CFG_TUD_DFU_XFER_BUFSIZE),
};

// esp_tinyusb truncates string descriptors to 31 characters (MAX_DESC_BUF_SIZE 32); the two UART strings are exactly 31.
// Pin names are the FPGA side, as in the Lite firmware (RX = FPGA receives = S3 TX). UART1 follows board.h (S3 TX11->GPIO5, S3 RX12<-GPIO3).
static char serial[13];
static const char *strings[STR_COUNT] = {
    [STR_LANGID] = (const char[]){0x09, 0x04}, [STR_MANUFACTURER] = "shrike-fi-dfu (unofficial)",
    [STR_PRODUCT] = "Shrike-Fi USB DFU", [STR_SERIAL] = serial, [STR_UART0] = "FPGA UART0 (RX GPIO6, TX GPIO4)",
    [STR_UART1] = "FPGA UART1 (RX GPIO5, TX GPIO3)", [STR_DFU_FLASH] = "Flash", [STR_DFU_CRAM] = "CRAM",
};
const char **usb_strings(int *count)
{
    uint8_t m[6];
    esp_efuse_mac_get_default(m);
    snprintf(serial, sizeof serial, "%02X%02X%02X%02X%02X%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    *count = STR_COUNT;
    return strings;
}
#endif
