idf_component_register(
    SRCS "Buttons.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES board AXP2101 Scheduler EventBus esp_driver_gpio esp_hw_support freertos log
)
