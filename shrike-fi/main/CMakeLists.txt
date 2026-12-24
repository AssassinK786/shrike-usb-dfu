idf_component_register(
    SRCS "../src/main.c" "../src/port_esp32s3.c" "../src/store_esp32.c" "../src/dfu.c" "../src/usb_descriptors.c" "../src/uart_bridge_esp32.c" "../src/ser_core.c" "../src/ser_esp.c"
         "../src/shared/slg47910.c" "../src/shared/dfu_core.c" "../src/shared/store.c"
    INCLUDE_DIRS "../src" "../src/shared"
    REQUIRES driver esp_timer esp_partition esp_rom spi_flash esp_hw_support esp_tinyusb esp_system soc esp_driver_uart)
target_compile_definitions(${COMPONENT_LIB} PRIVATE SLG_RESETS=1)
