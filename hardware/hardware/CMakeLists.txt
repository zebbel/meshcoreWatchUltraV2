idf_component_register(
    SRCS "hardware.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES
        System
        NVS
        board
        log
)
