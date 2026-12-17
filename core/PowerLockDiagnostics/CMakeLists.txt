idf_component_register(
    SRCS "PowerLockDiagnostics.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_pm
    PRIV_REQUIRES esp_timer freertos
)
