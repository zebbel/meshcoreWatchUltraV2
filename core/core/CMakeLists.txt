idf_component_register(
    SRCS "core.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES
        EventBus
        Startup
        log
        freertos
)
