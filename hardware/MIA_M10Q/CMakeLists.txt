idf_component_register(
    SRCS "MIA_M10Q.cpp" "UbxProtocol.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES PowerLockDiagnostics board AXP2101 Startup Scheduler esp_driver_uart esp_driver_gpio esp_pm esp_timer freertos log
)
