// SPDX-License-Identifier: MIT OR Apache-2.0
// shrike-fi-dfu: USB DFU (+ 2 CDC ports bridged to the FPGA) for the Shrike-Fi, native USB-C (GPIO19/20).
// Boot: configure the FPGA from the stored image (if any), then serve USB.
#include "board.h"
#include "dfu.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "fpga.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "store.h"
#include "tinyusb.h"
#include "uart_bridge.h"
#include "tinyusb_default_config.h"
#include "usb_desc.h"

static const char *TAG = "shrike-fi-dfu";

static void dfu_watch(void *arg)
{
    (void)arg;
    for (;;) { dfu_task(); vTaskDelay(pdMS_TO_TICKS(50)); }
}

#ifndef SERIAL_DFU
void app_main(void)
{
    gpio_reset_pin(BOARD_LED_PIN); gpio_set_direction(BOARD_LED_PIN, GPIO_MODE_OUTPUT);
    fpga_init();
    dfu_init();
    const uint8_t *img = store_get();
    if (img) ESP_LOGI(TAG, "stored image: configure -> %d", fpga_configure(img));
    tinyusb_config_t cfg = TINYUSB_CONFIG_FULL_SPEED(NULL, NULL);
    cfg.descriptor.device = &usb_device_desc;
    cfg.descriptor.string = usb_strings(&cfg.descriptor.string_count);
    cfg.descriptor.full_speed_config = usb_fs_config_desc;
    ESP_ERROR_CHECK(tinyusb_driver_install(&cfg));
    uart_bridge_init();
    uart_bridge_link(fpga_is_configured());
    xTaskCreate(dfu_watch, "dfu_watch", 3072, NULL, 4, NULL);
    bool on = false;
    for (;;) {
        on = !on; gpio_set_level(BOARD_LED_PIN, dfu_busy() ? 1 : on);
        vTaskDelay(pdMS_TO_TICKS(fpga_is_configured() ? 500 : 100));
    }
}
#endif
