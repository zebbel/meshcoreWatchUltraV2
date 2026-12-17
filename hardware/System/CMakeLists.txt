idf_component_register(
    SRCS "System.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES PowerLockDiagnostics
        esp_pm
        esp_common
        log
        esp_driver_usb_serial_jtag
        esp_psram
        esp_system
        freertos
        Scheduler
)
