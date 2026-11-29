set(verification_sources)
set(verification_dependencies)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/HardwareVerification.cpp")
    list(APPEND verification_sources "HardwareVerification.cpp")
    list(APPEND verification_dependencies TimeService MIA_M10Q PCF85063A Scheduler esp_system)
endif()
idf_component_register(
    SRCS "hardware.cpp" ${verification_sources}
    INCLUDE_DIRS "include"
    PRIV_REQUIRES System NVS board AXP2101 XL9555 Startup Bluetooth log ${verification_dependencies}
)
if(verification_sources)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE HARDWARE_VERIFICATION_ENABLED=1)
endif()
