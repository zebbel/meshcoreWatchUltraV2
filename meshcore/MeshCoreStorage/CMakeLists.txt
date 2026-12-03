idf_component_register(
    SRCS "IdentityStore.cpp" "MeshCoreStorage.cpp" "StorageRecords.cpp" "StorageValidation.cpp" "StorageReset.cpp" "DevicePreferences.cpp" "ResetJournal.cpp"
    INCLUDE_DIRS "include"
    REQUIRES MeshCorePort esp_common
    PRIV_REQUIRES NVS SD log esp_timer fatfs
)
