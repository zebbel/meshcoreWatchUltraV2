idf_component_register(
    SRCS "CompanionProtocol.cpp" "CompanionIdentity.cpp" "CompanionContacts.cpp" "CompanionSettings.cpp" "CompanionMessaging.cpp" "CompanionAdvanced.cpp" "BleTransportAdapter.cpp"
    INCLUDE_DIRS "include"
    REQUIRES MeshCoreStorage Bluetooth esp_common
    PRIV_REQUIRES MeshCorePort log heap
)
