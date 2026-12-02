idf_component_register(
    SRCS "EventBus.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES freertos log Scheduler
)
idf_build_get_property(verification MESHCORE_HARDWARE_VERIFICATION)
if(verification)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MESHCORE_VERIFY_INTEGRATION=1)
endif()
