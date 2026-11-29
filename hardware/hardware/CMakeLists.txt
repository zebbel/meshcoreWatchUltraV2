set(verification_source "${CMAKE_CURRENT_LIST_DIR}/HardwareVerification.cpp")
set(verification_sources)
set(verification_dependencies)
if(EXISTS "${verification_source}")
    list(APPEND verification_sources "HardwareVerification.cpp")
    list(APPEND verification_dependencies Scheduler PCF85063A)
endif()

idf_component_register(
    SRCS "hardware.cpp" ${verification_sources}
    INCLUDE_DIRS "include"
    PRIV_REQUIRES
        System
        NVS
        board
        AXP2101
        XL9555
        Startup
        Bluetooth
        log
        ${verification_dependencies}
)

if(EXISTS "${verification_source}")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE HARDWARE_VERIFICATION_ENABLED=1)
endif()