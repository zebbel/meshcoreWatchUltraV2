# The current manual verification is compiled and run whenever its source exists.
set(verification_sources)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/HardwareVerification.cpp")
    list(APPEND verification_sources "HardwareVerification.cpp")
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
        MIA_M10Q
        log
        Scheduler
        heap
        esp_pm
)

if(verification_sources)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE HARDWARE_VERIFICATION_ENABLED=1)
endif()
