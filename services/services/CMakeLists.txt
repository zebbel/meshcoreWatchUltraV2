idf_component_register(
    SRCS "services.cpp" "CompanionPlatformBridge.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES TimeService meshcore AXP2101 MIA_M10Q MCUTemperature Scheduler freertos log
)
