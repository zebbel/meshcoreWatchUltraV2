idf_component_register(
    SRCS "PowerService.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES meshcore GPSService TimeService MIA_M10Q AXP2101 BHI260AP CST9217 XL9555 Scheduler Startup freertos heap log esp_pm
)
