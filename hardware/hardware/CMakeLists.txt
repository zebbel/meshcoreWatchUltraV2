# Hardware coordinator only. The optional HardwareVerification.cpp is
# selected exclusively by main/CMakeLists.txt as an alternative app_main.
# Do not use SRC_DIRS here: it would also compile the verification entry point.
idf_component_register(
    SRCS "hardware.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES System NVS board AXP2101 XL9555 Startup log
)
