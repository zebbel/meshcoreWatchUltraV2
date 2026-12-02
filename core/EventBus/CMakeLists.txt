idf_component_register(
    SRCS "EventBus.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES freertos log Scheduler
)
