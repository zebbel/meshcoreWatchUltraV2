idf_component_register(
    SRCS "XL9555.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES board esp_driver_i2c freertos log
)
