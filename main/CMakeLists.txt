# Manual verification is an explicitly selected alternative entry point. The
# normal build compiles main.cpp only and has no fixture hooks/dependencies.
idf_build_get_property(verification MESHCORE_HARDWARE_VERIFICATION)
idf_build_get_property(verify_writes MESHCORE_VERIFY_STORAGE_WRITES)
set(app_source "main.cpp")
set(verification_requires "")
if(verification)
    set(app_source "../hardware/hardware/HardwareVerification.cpp")
    set(verification_requires Scheduler MeshCoreStorage log)
endif()
idf_component_register(
    SRCS "${app_source}"
    PRIV_REQUIRES core hardware meshcore services watch_ui ${verification_requires}
)
if(verification AND verify_writes)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MESHCORE_VERIFY_STORAGE_WRITES=1)
endif()
