idf_component_register(
    SRCS "PowerDiagnostics.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_pm esp_hw_support esp_timer esp_driver_gpio freertos log
                  board BHI260AP Buttons Scheduler AXP2101 Bluetooth
)
