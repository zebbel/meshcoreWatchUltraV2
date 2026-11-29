idf_component_register(
    SRCS "meshcore.cpp" "MeshCoreTask.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES log MeshCorePort Startup Scheduler EventBus freertos
)
