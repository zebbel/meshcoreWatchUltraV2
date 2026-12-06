idf_component_register(
    SRCS "AXP2101.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES board NVS EventBus Scheduler esp_driver_gpio esp_driver_i2c esp_driver_usb_serial_jtag esp_hw_support freertos log
)
