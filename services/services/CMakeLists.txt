idf_component_register(
    SRCS "services.cpp" "CompanionPlatformBridge.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES SleepDiagnosticsService TimeService GPSService PowerService USBStorageService Startup meshcore AXP2101 MCUTemperature Scheduler freertos log
)
