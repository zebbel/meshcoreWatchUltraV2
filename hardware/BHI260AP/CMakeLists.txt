# Root configuration initializes pinned Git submodules; this component only verifies them.
get_filename_component(bosch_dir "${CMAKE_CURRENT_LIST_DIR}/../../third_party/BHI2xy_SensorAPI" ABSOLUTE)
set(bosch_firmware "${bosch_dir}/firmware/bhi260ap_klio/BHI260AP_klio.fw")

# ESP-IDF's early component-requirements scan does not run target operations.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    include("${CMAKE_CURRENT_LIST_DIR}/verify_bosch.cmake")
endif()

idf_component_register(
    SRCS "BHI260AP.cpp" "${bosch_dir}/bhy2.c" "${bosch_dir}/bhy2_hif.c" "${bosch_dir}/bhy2_parse.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "${bosch_dir}"
    REQUIRES esp_common
    PRIV_REQUIRES board AXP2101 EventBus Scheduler esp_driver_gpio esp_driver_i2c esp_hw_support esp_rom heap freertos log
    EMBED_FILES "${bosch_firmware}"
)
