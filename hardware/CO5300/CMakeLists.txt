idf_component_register(
    SRCS "CO5300.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES board AXP2101 XL9555 esp_lcd esp_driver_spi esp_driver_gpio freertos heap log esp_timer esp_hw_support
)
