include("${CMAKE_CURRENT_LIST_DIR}/../application/sources.cmake")

idf_component_register(
    SRCS "watch_ui.cpp" "EventBridge.cpp" "TimerManager.cpp" "ScreenManager.cpp" ${WATCH_UI_APPLICATION_SOURCES}
         "../generated/ui.c" "../generated/screens.c"
         "../generated/images.c" "../generated/styles.c"
         "../generated/ui_font_clock96.c"
    INCLUDE_DIRS "include" "../application/include"
    PRIV_INCLUDE_DIRS "../generated" "../application"
    REQUIRES EventBus LvglPort
    PRIV_REQUIRES
        log freertos esp_timer Scheduler Startup CO5300 CST9217 Buttons AXP2101 BHI260AP
        meshcore GPSService TimeService PowerService
)

# Preserve the generated file and its private currentScreen bookkeeping.
set_property(SOURCE "${CMAKE_CURRENT_LIST_DIR}/../generated/ui.c" APPEND PROPERTY
    COMPILE_DEFINITIONS "loadScreen=watch_ui_generated_loadScreen")
