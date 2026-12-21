idf_component_register(
    SRCS "SleepDiagnosticsService.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common PowerLockDiagnostics
    PRIV_REQUIRES esp_pm esp_hw_support freertos AXP2101 System Scheduler
)
