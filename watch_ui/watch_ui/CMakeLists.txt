idf_component_register(
    SRCS "watch_ui.cpp" "WatchApplication.cpp"
         "../generated/ui.c" "../generated/screens.c"
         "../generated/images.c" "../generated/styles.c"
         "../generated/ui_font_clock96.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "../generated"
    PRIV_REQUIRES
        log freertos esp_timer Startup LvglPort CO5300 CST9217 Buttons AXP2101 BHI260AP
        meshcore GPSService TimeService PowerService
)
