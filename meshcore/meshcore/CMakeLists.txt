idf_component_register(
    SRCS "meshcore.cpp" "MeshCoreTask.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common MeshCorePort MeshCoreStorage MeshCoreCompanion
    PRIV_REQUIRES log Startup Scheduler EventBus freertos heap
)
