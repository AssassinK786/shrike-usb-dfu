// SPDX-License-Identifier: MIT OR Apache-2.0
//
// What the board tells the host about itself over USB.
//
// Adapted from zapta/pico2-ice-usb-dfu src/usb_descriptors.c (MIT OR Apache-2.0).
//
//   interfaces 0-1: serial port "FPGA UART0" (CDC ACM)
//   interfaces 2-3: serial port "FPGA UART1" (CDC ACM)
//   interface 4:    DFU, alternate settings "Flash" and "CRAM"
//
// A Microsoft OS 2.0 descriptor makes Windows give the DFU interface
// the WinUSB driver by itself, so tools such as dfu-util work there
// with no driver to install. The serial ports use the OS's own driver
// everywhere.

#include <string.h>

#include "dfu.h"
#include "pico/unique_id.h"
#include "pico/usb_reset.h"
#include "tusb.h"

// pid.codes TEST vid/pid (https://pid.codes/1209/0001/): development only.
// A real PID must be obtained before any release.
// TEST_ID_2E8A (CMake option, default off) uses 2e8a:000a so a usbipd-win binding made for the
// previous firmware still applies on an unattended bench. Never ship with it.
#ifdef TEST_ID_2E8A
#define USB_VID         0x2E8A
#define USB_PID         0x000A
#else
#define USB_VID         0x1209
#define USB_PID         0x0001
#endif
#define USB_BCD_DEVICE  0x0100

enum {
    ITF_UART0_CTRL = 0,
    ITF_UART0_DATA,
    ITF_UART1_CTRL,
    ITF_UART1_DATA,
    ITF_DFU,
    ITF_RESET,  // picotool reset interface (picotool reboot -f / -u)
    ITF_COUNT,
};

enum {
    STR_LANGID = 0,
    STR_MANUFACTURER,
    STR_PRODUCT,
    STR_SERIAL,
    STR_UART0,
    STR_UART1,
    STR_DFU_FLASH,  // one string per DFU alternate setting, in order
    STR_DFU_CRAM,
    STR_RESET,
};

#define EP_UART0_NOTIFY 0x81
#define EP_UART0_OUT    0x02
#define EP_UART0_IN     0x82
#define EP_UART1_NOTIFY 0x83
#define EP_UART1_OUT    0x04
#define EP_UART1_IN     0x84

// Vendor request code the host uses to fetch the MS OS 2.0 descriptor.
#define VENDOR_REQUEST_MICROSOFT 1

// --- Device ---

static const tusb_desc_device_t device_descriptor = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0210,  // 2.1: has a BOS descriptor
    // Interface Association Descriptors (several functions)
    .bDeviceClass       = TUSB_CLASS_MISC,
    .bDeviceSubClass    = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol    = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = USB_VID,
    .idProduct          = USB_PID,
    .bcdDevice          = USB_BCD_DEVICE,
    .iManufacturer      = STR_MANUFACTURER,
    .iProduct           = STR_PRODUCT,
    .iSerialNumber      = STR_SERIAL,
    .bNumConfigurations = 1,
};

const uint8_t *tud_descriptor_device_cb(void)
{
    return (const uint8_t *)&device_descriptor;
}

// --- Configuration ---

#define DFU_ATTRIBUTES (DFU_ATTR_CAN_DOWNLOAD | DFU_ATTR_CAN_UPLOAD | DFU_ATTR_MANIFESTATION_TOLERANT)
#define DFU_DETACH_TIMEOUT_MS 1000

#define CONFIG_TOTAL_LEN \
    (TUD_CONFIG_DESC_LEN + 2 * TUD_CDC_DESC_LEN + TUD_DFU_DESC_LEN(DFU_ALT_COUNT) + TUD_RPI_RESET_DESC_LEN)

static const uint8_t configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, CONFIG_TOTAL_LEN, 0x00, 500),
    TUD_CDC_DESCRIPTOR(ITF_UART0_CTRL, STR_UART0, EP_UART0_NOTIFY, 8,
                       EP_UART0_OUT, EP_UART0_IN, CFG_TUD_CDC_EP_BUFSIZE),
    TUD_CDC_DESCRIPTOR(ITF_UART1_CTRL, STR_UART1, EP_UART1_NOTIFY, 8,
                       EP_UART1_OUT, EP_UART1_IN, CFG_TUD_CDC_EP_BUFSIZE),
    TUD_DFU_DESCRIPTOR(ITF_DFU, DFU_ALT_COUNT, STR_DFU_FLASH, DFU_ATTRIBUTES,
                       DFU_DETACH_TIMEOUT_MS, CFG_TUD_DFU_XFER_BUFSIZE),
    TUD_RPI_RESET_DESCRIPTOR(ITF_RESET, STR_RESET),
};

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return configuration_descriptor;
}

// --- BOS and Microsoft OS 2.0 ---

#define MS_OS_DFU_LEN     0xB2  // header + the DFU function (as in zapta's descriptor)
#define MS_OS_20_DESC_LEN (MS_OS_DFU_LEN + RPI_RESET_MS_OS_20_DESC_LEN)
#define BOS_TOTAL_LEN     (TUD_BOS_DESC_LEN + TUD_BOS_MICROSOFT_OS_DESC_LEN)

static const uint8_t bos_descriptor[] = {
    TUD_BOS_DESCRIPTOR(BOS_TOTAL_LEN, 1),
    TUD_BOS_MS_OS_20_DESCRIPTOR(MS_OS_20_DESC_LEN, VENDOR_REQUEST_MICROSOFT),
};

const uint8_t *tud_descriptor_bos_cb(void)
{
    return bos_descriptor;
}

// WinUSB for the DFU interface, with a device interface GUID so libusb
// (and so dfu-util) finds it. The GUID is this firmware's own.
static const uint8_t ms_os_20_descriptor[] = {
    // Set header: length, type, Windows version (8.1), total length
    U16_TO_U8S_LE(0x000A), U16_TO_U8S_LE(MS_OS_20_SET_HEADER_DESCRIPTOR),
    U32_TO_U8S_LE(0x06030000), U16_TO_U8S_LE(MS_OS_20_DESC_LEN),

    // Configuration subset header: length, type, configuration index, reserved, length
    U16_TO_U8S_LE(0x0008), U16_TO_U8S_LE(MS_OS_20_SUBSET_HEADER_CONFIGURATION),
    0, 0, U16_TO_U8S_LE(MS_OS_20_DESC_LEN - 0x0A),

    // Function subset header: length, type, first interface, reserved, length
    U16_TO_U8S_LE(0x0008), U16_TO_U8S_LE(MS_OS_20_SUBSET_HEADER_FUNCTION),
    ITF_DFU, 0, U16_TO_U8S_LE(MS_OS_DFU_LEN - 0x0A - 0x08),

    // Compatible ID: WINUSB
    U16_TO_U8S_LE(0x0014), U16_TO_U8S_LE(MS_OS_20_FEATURE_COMPATBLE_ID),
    'W', 'I', 'N', 'U', 'S', 'B', 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,

    // Registry property: DeviceInterfaceGUIDs (REG_MULTI_SZ)
    U16_TO_U8S_LE(MS_OS_DFU_LEN - 0x0A - 0x08 - 0x08 - 0x14),
    U16_TO_U8S_LE(MS_OS_20_FEATURE_REG_PROPERTY),
    U16_TO_U8S_LE(0x0007), U16_TO_U8S_LE(0x002A),
    'D', 0, 'e', 0, 'v', 0, 'i', 0, 'c', 0, 'e', 0, 'I', 0, 'n', 0, 't', 0, 'e', 0,
    'r', 0, 'f', 0, 'a', 0, 'c', 0, 'e', 0, 'G', 0, 'U', 0, 'I', 0, 'D', 0, 's', 0, 0, 0,
    U16_TO_U8S_LE(0x0050),
    // {6347BC9A-DB6C-4451-ADF1-1A84459B772B}
    '{', 0, '6', 0, '3', 0, '4', 0, '7', 0, 'B', 0, 'C', 0, '9', 0, 'A', 0, '-', 0, 'D', 0, 'B', 0, '6', 0, 'C', 0, '-', 0, '4', 0, '4', 0, '5', 0, '1', 0, '-', 0, 'A', 0, 'D', 0, 'F', 0, '1', 0, '-', 0, '1', 0, 'A', 0, '8', 0, '4', 0, '4', 0, '5', 0, '9', 0, 'B', 0, '7', 0, '7', 0, '2', 0, 'B', 0, '}', 0, 0, 0, 0, 0,

    RPI_RESET_MS_OS_20_DESCRIPTOR(ITF_RESET)
};

TU_VERIFY_STATIC(sizeof(ms_os_20_descriptor) == MS_OS_20_DESC_LEN, "MS OS 2.0 descriptor size");

bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, tusb_control_request_t const *request)
{
    if (stage != CONTROL_STAGE_SETUP) {
        return true;
    }
    // wIndex 7: MS_OS_20_DESCRIPTOR_INDEX
    if (request->bRequest == VENDOR_REQUEST_MICROSOFT && request->wIndex == 7) {
        return tud_control_xfer(rhport, request, (void *)(uintptr_t)ms_os_20_descriptor,
                                sizeof(ms_os_20_descriptor));
    }
    return false;
}

// --- Strings ---

static const char *const strings[] = {
    [STR_MANUFACTURER] = "shrike-usb-dfu (unofficial)",
    [STR_PRODUCT]      = "Shrike Lite USB DFU",
    [STR_UART0]       = "FPGA UART0 (RX GPIO6, TX GPIO4)",
    [STR_UART1]       = "FPGA UART1 (RX GPIO17, TX GPIO18)",
    [STR_DFU_FLASH]    = "Flash",
    [STR_DFU_CRAM]     = "CRAM",
    [STR_RESET]        = "Reset",
};

#define MAX_STRING_CHARS 40
static uint16_t string_buffer[1 + MAX_STRING_CHARS];

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    const char *s;
    size_t count;

    if (index == STR_LANGID) {
        string_buffer[1] = 0x0409;  // English (US)
        count = 1;
    } else {
        if (index == STR_SERIAL) {
            pico_get_unique_board_id_string(serial, sizeof serial);
            s = serial;
        } else if (index < TU_ARRAY_SIZE(strings) && strings[index] != NULL) {
            s = strings[index];
        } else {
            return NULL;
        }
        count = strlen(s);
        if (count > MAX_STRING_CHARS) {
            count = MAX_STRING_CHARS;
        }
        for (size_t i = 0; i < count; i++) {
            string_buffer[1 + i] = (uint8_t)s[i];
        }
    }
    string_buffer[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * count + 2));
    return string_buffer;
}
