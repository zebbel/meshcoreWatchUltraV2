idf_component_register(
    SRCS "IdentityStore.cpp" "MeshCoreStorage.cpp" "StorageRecords.cpp" "StorageValidation.cpp" "StorageReset.cpp" "DevicePreferences.cpp" "ResetJournal.cpp"
    INCLUDE_DIRS "include"
    REQUIRES MeshCorePort esp_common
    PRIV_REQUIRES NVS SD log esp_timer fatfs
)
# Optional build-time override; default lives in MeshCoreStorageConfig.h.
if(DEFINED MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS)
    if(NOT "${MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS}" MATCHES "^[1-9][0-9]*$" OR
       MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS GREATER 4294967295)
        message(FATAL_ERROR "MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS must be an integer in 1..4294967295")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PUBLIC MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=${MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS})
endif()
