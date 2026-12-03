idf_component_register(
    SRCS "meshcore.cpp" "MeshCoreTask.cpp" "MeshCoreSnapshots.cpp" "MeshCoreCompanionHost.cpp" "MeshCoreCommands.cpp" "MeshCoreLifecycle.cpp" "MeshCorePower.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common MeshCorePort MeshCoreStorage MeshCoreCompanion MeshCoreEngine
    PRIV_REQUIRES log Startup Scheduler EventBus freertos heap esp_system AXP2101 SD Bluetooth
)
