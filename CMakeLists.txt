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
