idf_component_register(
    SRCS "MeshCoreEngine.cpp" "PacketPool.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common MeshCorePort MeshCoreStorage
    PRIV_REQUIRES esp_timer log
)
