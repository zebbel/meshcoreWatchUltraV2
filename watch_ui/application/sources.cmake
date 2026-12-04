# User application sources, compiled into the existing WatchUI component.
# This is intentionally not an independent ESP-IDF component: the application
# and framework have a single LVGL/task owner and no circular REQUIRES edge.
set(WATCH_UI_APPLICATION_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/Application.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/DisplayPolicy.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/screens/MainScreen.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/screens/ChargingScreen.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/screens/PairingScreen.cpp"
)
