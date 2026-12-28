include("${CMAKE_CURRENT_LIST_DIR}/../application/sources.cmake")

# EEZ exports new C files for images, fonts and other generated assets.
# Re-run idf.py reconfigure after adding/removing generated files.
# No CONFIGURE_DEPENDS: ESP-IDF also evaluates component manifests in script mode.
file(GLOB EEZ_GENERATED_SOURCES LIST_DIRECTORIES false
    "${CMAKE_CURRENT_LIST_DIR}/../generated/*.c")

idf_component_register(
    SRCS "watch_ui.cpp" "EventBridge.cpp" "TimerManager.cpp" "ScreenManager.cpp" ${WATCH_UI_APPLICATION_SOURCES}
         ${EEZ_GENERATED_SOURCES}
    INCLUDE_DIRS "include" "../application/include"
    PRIV_INCLUDE_DIRS "../generated" "../application"
    REQUIRES EventBus LvglPort
    PRIV_REQUIRES
        log freertos esp_timer Scheduler Startup CO5300 CST9217 Buttons AXP2101 BHI260AP
        meshcore GPSService TimeService PowerService SleepDiagnosticsService Bluetooth SD
        USBStorageService
)

# Preserve the generated file and its private currentScreen bookkeeping.
set_property(SOURCE "${CMAKE_CURRENT_LIST_DIR}/../generated/ui.c" APPEND PROPERTY
    COMPILE_DEFINITIONS "loadScreen=watch_ui_generated_loadScreen")
