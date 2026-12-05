idf_component_register(
    SRCS "hardware.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES System NVS board AXP2101 XL9555 CO5300 CST9217 Buttons BHI260AP PowerDiagnostics Startup log
)
