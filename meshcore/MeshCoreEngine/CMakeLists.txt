idf_component_register(
    SRCS "EngineDataset.cpp" "MeshCoreEngine.cpp" "EngineReceive.cpp" "EngineMessaging.cpp" "EngineSync.cpp" "EngineScope.cpp" "EngineAdvanced.cpp" "EngineData.cpp" "PacketPool.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common MeshCorePort MeshCoreStorage
    PRIV_REQUIRES esp_timer log
)
