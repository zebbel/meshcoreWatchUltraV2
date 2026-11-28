idf_component_register(
    SRCS "Scheduler.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES freertos log esp_timer
)
