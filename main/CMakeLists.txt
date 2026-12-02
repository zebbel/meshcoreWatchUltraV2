# Manual verification is an explicitly selected alternative entry point. The
# normal build uses main.cpp, never the fixture.
idf_build_get_property(verification MESHCORE_HARDWARE_VERIFICATION)
idf_build_get_property(verify_live_sync MESHCORE_VERIFY_LIVE_SYNC)
idf_build_get_property(verify_writes MESHCORE_VERIFY_STORAGE_WRITES)
idf_build_get_property(verify_restart MESHCORE_VERIFY_BLE_RESTART)
set(app_source "main.cpp")
set(verification_requires "")
set(verification_include "")
if(verification)
    set(app_source "../hardware/hardware/HardwareVerification.cpp"
        "verification/VerifyAdverts.cpp"
        "verification/VerifyMessages.cpp"
        "verification/VerifyInbox.cpp"
        "verification/VerifySync.cpp"
        "verification/VerifyAdvanced.cpp"
        "verification/VerifyProtocol.cpp"
        "verification/VerifyIntegration.cpp"
        "verification/VerifyLiveIntegration.cpp"
        "verification/VerifyStability.cpp"
        "verification/VerifyScope.cpp"
        "verification/VerifyData.cpp"
        "verification/VerifyCli.cpp"
        "verification/VerifyLocal.cpp"
        "verification/VerifyReset.cpp"
    )
    set(verification_include "verification")
    set(verification_requires Scheduler EventBus MeshCoreStorage Bluetooth AXP2101 heap esp_pm esp_hw_support log)
endif()
idf_component_register(
    SRCS ${app_source}
    PRIV_INCLUDE_DIRS "." ${verification_include}
    PRIV_REQUIRES core hardware meshcore services watch_ui ${verification_requires}
)
if(verification AND verify_live_sync)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MESHCORE_VERIFY_LIVE_SYNC=1)
endif()
if(verification AND verify_writes)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MESHCORE_VERIFY_STORAGE_WRITES=1)
endif()

if(verification AND verify_restart)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MESHCORE_VERIFY_BLE_RESTART=1)
endif()
