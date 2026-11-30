idf_component_register(SRCS "MCUTemperature.cpp" INCLUDE_DIRS "include"
    REQUIRES esp_common PRIV_REQUIRES esp_driver_tsens log)
