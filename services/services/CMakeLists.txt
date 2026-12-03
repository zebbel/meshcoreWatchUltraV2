idf_component_register(
    SRCS "services.cpp" "CompanionPlatformBridge.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES TimeService GPSService Startup meshcore AXP2101 MCUTemperature Scheduler freertos log
)
