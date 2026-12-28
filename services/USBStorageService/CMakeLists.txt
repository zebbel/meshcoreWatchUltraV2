idf_component_register(
    SRCS "USBStorageService.cpp" "UsbMsc.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES System AXP2101 SD meshcore PowerService Startup Scheduler
        esp_hw_support esp_hal_usb esp_blockdev freertos log
)
