cmake_minimum_required(VERSION 3.22)

list(APPEND EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/core"
    "${CMAKE_CURRENT_LIST_DIR}/hardware"
    "${CMAKE_CURRENT_LIST_DIR}/meshcore"
    "${CMAKE_CURRENT_LIST_DIR}/services"
    "${CMAKE_CURRENT_LIST_DIR}/watch_ui"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
# Export the optional fixture selection to ESP-IDF's early component-requirements
# expansion (separate CMake process), not only the normal configure pass.
option(MESHCORE_HARDWARE_VERIFICATION "Build the isolated manual hardware verification entry point" OFF)
option(MESHCORE_VERIFY_LIVE_SYNC "Exercise finite live synchronization (verification only)" OFF)
option(MESHCORE_VERIFY_STORAGE_WRITES "Exercise storage on a disposable SD card (verification only)" OFF)
option(MESHCORE_VERIFY_BLE_RESTART "Exercise one companion stop/restart after authenticated app traffic (verification only)" OFF)
# Protocol v14 is now permanent; fail clearly on a stale opt-in cache.
if(MESHCORE_VERIFY_PROTOCOL_V14)
    message(FATAL_ERROR "MESHCORE_VERIFY_PROTOCOL_V14 is obsolete; protocol v14 is unconditional. Remove the old -D flag and run idf.py fullclean (or reconfigure once with -D MESHCORE_VERIFY_PROTOCOL_V14=OFF).")
endif()
if((MESHCORE_VERIFY_LIVE_SYNC OR MESHCORE_VERIFY_STORAGE_WRITES OR MESHCORE_VERIFY_BLE_RESTART) AND NOT MESHCORE_HARDWARE_VERIFICATION)
    message(FATAL_ERROR "Verification options require MESHCORE_HARDWARE_VERIFICATION=ON")
endif()
if(MESHCORE_VERIFY_LIVE_SYNC AND (MESHCORE_VERIFY_STORAGE_WRITES OR MESHCORE_VERIFY_BLE_RESTART))
    message(FATAL_ERROR "Live sync fixture requires storage writes and BLE restart fixtures OFF")
endif()
idf_build_set_property(MESHCORE_VERIFY_LIVE_SYNC "${MESHCORE_VERIFY_LIVE_SYNC}")
idf_build_set_property(MESHCORE_HARDWARE_VERIFICATION "${MESHCORE_HARDWARE_VERIFICATION}")
idf_build_set_property(MESHCORE_VERIFY_STORAGE_WRITES "${MESHCORE_VERIFY_STORAGE_WRITES}")
idf_build_set_property(MESHCORE_VERIFY_BLE_RESTART "${MESHCORE_VERIFY_BLE_RESTART}")
project(meshcoreWatchUltraV2)
