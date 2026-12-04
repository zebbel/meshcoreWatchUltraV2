include("${CMAKE_CURRENT_LIST_DIR}/../application/sources.cmake")

idf_component_register(
    SRCS "watch_ui.cpp" "EventBridge.cpp" "TimerManager.cpp" ${WATCH_UI_APPLICATION_SOURCES}
         "../generated/ui.c" "../generated/screens.c"
         "../generated/images.c" "../generated/styles.c"
         "../generated/ui_font_clock96.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "../generated" "../application"
    REQUIRES EventBus
    PRIV_REQUIRES
        log freertos esp_timer Startup LvglPort CO5300 CST9217 Buttons AXP2101 BHI260AP
        meshcore GPSService TimeService PowerService
)
