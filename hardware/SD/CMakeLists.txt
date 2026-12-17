idf_component_register(
    SRCS "SD.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES PowerLockDiagnostics board AXP2101 XL9555 fatfs sdmmc esp_driver_sdspi esp_driver_gpio freertos log esp_pm
)
