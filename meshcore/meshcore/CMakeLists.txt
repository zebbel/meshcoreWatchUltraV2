idf_component_register(
    SRCS "meshcore.cpp" "MeshCoreTask.cpp" "MeshCoreSnapshots.cpp" "MeshCoreCompanionHost.cpp" "MeshCoreCommands.cpp" "MeshCoreLifecycle.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common MeshCorePort MeshCoreStorage MeshCoreCompanion MeshCoreEngine
    PRIV_REQUIRES log Startup Scheduler EventBus freertos heap esp_system AXP2101 SD Bluetooth
)

# Explicit test-only hooks. Never enable for the ordinary app_main.
idf_build_get_property(verification MESHCORE_HARDWARE_VERIFICATION)
idf_build_get_property(verify_live_sync MESHCORE_VERIFY_LIVE_SYNC)
if(verification AND verify_live_sync)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MESHCORE_VERIFY_LIVE_SYNC=1)
endif()
if(verification)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MESHCORE_VERIFY_INTEGRATION=1)
endif()
