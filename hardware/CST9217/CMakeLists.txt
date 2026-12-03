idf_component_register(
    SRCS "CST9217.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES board XL9555 AXP2101 Scheduler EventBus esp_driver_gpio esp_driver_i2c esp_hw_support freertos log
)
