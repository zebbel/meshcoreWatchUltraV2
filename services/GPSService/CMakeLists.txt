idf_component_register(
    SRCS "GPSService.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES EventBus MIA_M10Q Scheduler Startup freertos log
)
