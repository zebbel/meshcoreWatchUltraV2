idf_component_register(
    SRCS "CompanionProtocol.cpp" "CompanionIdentity.cpp" "CompanionContacts.cpp" "CompanionSettings.cpp" "CompanionMessaging.cpp" "CompanionAdvanced.cpp" "BleTransportAdapter.cpp"
    INCLUDE_DIRS "include"
    REQUIRES MeshCoreStorage Bluetooth esp_common
    PRIV_REQUIRES MeshCorePort log heap
)

# Explicit v14 candidate. Never enable in an ordinary app build until acceptance.
idf_build_get_property(verification MESHCORE_HARDWARE_VERIFICATION)
if(MESHCORE_VERIFY_PROTOCOL_V14)
    if(NOT verification)
        message(FATAL_ERROR "MESHCORE_VERIFY_PROTOCOL_V14 requires MESHCORE_HARDWARE_VERIFICATION")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PUBLIC MESHCORE_VERIFY_PROTOCOL_V14=1)
endif()
