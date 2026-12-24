#ifndef USB_DESC_H
#define USB_DESC_H
#include "tusb.h"
extern const tusb_desc_device_t usb_device_desc;
extern const uint8_t usb_fs_config_desc[];
const char **usb_strings(int *count);
#endif
