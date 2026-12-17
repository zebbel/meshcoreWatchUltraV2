idf_component_register(
    SRCS "SleepDiagnosticsService.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common PowerLockDiagnostics
    PRIV_REQUIRES esp_pm esp_timer esp_hw_support heap freertos AXP2101 System Scheduler
)
