cmake_minimum_required(VERSION 3.22)

# Populate pinned Git dependencies before ESP-IDF scans component sources.
include("${CMAKE_CURRENT_LIST_DIR}/cmake/EnsureSubmodules.cmake")
meshcore_ensure_submodules("${CMAKE_CURRENT_LIST_DIR}")

list(APPEND EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/core"
    "${CMAKE_CURRENT_LIST_DIR}/hardware"
    "${CMAKE_CURRENT_LIST_DIR}/meshcore"
    "${CMAKE_CURRENT_LIST_DIR}/services"
    "${CMAKE_CURRENT_LIST_DIR}/watch_ui"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(meshcoreWatchUltraV2)

# Stage 8.13: optimize only the pinned LVGL component. Keep the global
# sdkconfig optimization and assertion policy, and other components, intact.
# Apply after project() so the managed component library already exists.
# Unconditional repository-owned policy; no machine-local cache switch.
idf_component_get_property(meshcore_lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_compile_options(${meshcore_lvgl_lib} PRIVATE -O2)
message(STATUS "Stage 8.13: LVGL compiler optimization -O2 (${meshcore_lvgl_lib})")
