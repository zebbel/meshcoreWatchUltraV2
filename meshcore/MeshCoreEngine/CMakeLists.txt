idf_component_register(
    SRCS "MeshCoreEngine.cpp" "EngineReceive.cpp" "EngineDataset.cpp" "EngineMessaging.cpp" "EngineSync.cpp" "EngineScope.cpp" "EngineAdvanced.cpp" "EngineData.cpp" "PacketPool.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common MeshCorePort MeshCoreStorage
    PRIV_REQUIRES esp_timer log
)
# PUBLIC because verification changes the NativeEngine class layout.
idf_build_get_property(verification MESHCORE_HARDWARE_VERIFICATION)
if(verification AND MESHCORE_VERIFY_LIVE_SYNC)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC MESHCORE_VERIFY_LIVE_SYNC=1)
endif()
