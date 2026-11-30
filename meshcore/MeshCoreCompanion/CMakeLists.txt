idf_component_register(
    SRCS "CompanionProtocol.cpp" "BleTransportAdapter.cpp"
    INCLUDE_DIRS "include"
    REQUIRES MeshCoreStorage Bluetooth esp_common
    PRIV_REQUIRES MeshCorePort log
)
