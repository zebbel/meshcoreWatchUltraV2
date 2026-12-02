idf_component_register(
    SRCS "MeshCoreEngine.cpp" "EngineReceive.cpp" "EngineDataset.cpp" "EngineMessaging.cpp" "EngineSync.cpp" "EngineScope.cpp" "EngineAdvanced.cpp" "EngineData.cpp" "PacketPool.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common MeshCorePort MeshCoreStorage
    PRIV_REQUIRES esp_timer log
)
