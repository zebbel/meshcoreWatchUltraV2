idf_component_register(
    SRCS "SX1262.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES board AXP2101 XL9555 esp_driver_spi esp_driver_gpio esp_hw_support esp_timer freertos log esp_rom
)
