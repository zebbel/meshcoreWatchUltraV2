# Project-owned build integration. Never write into the Bosch submodule.
set(bosch_revision "177681d120ac42760c9f19505697ccd5c7103e87")
set(bosch_files LICENSE bhy2.c bhy2.h bhy2_defs.h bhy2_hif.c bhy2_hif.h bhy2_parse.c bhy2_parse.h firmware/bhi260ap_klio/BHI260AP_klio.fw)
set(bosch_help "Initialize the pinned Bosch Git submodule (see docs/BHI260AP.md). For an existing Git checkout with the gitlink recorded: git submodule update --init --recursive")

find_package(Git REQUIRED)
foreach(name IN LISTS bosch_files)
    if(NOT EXISTS "${bosch_dir}/${name}")
        message(FATAL_ERROR "BHI260AP dependency missing: ${name}. ${bosch_help}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${bosch_dir}/${name}")
endforeach()

# A missing/unregistered submodule must not accidentally resolve the parent HEAD.
if(NOT EXISTS "${bosch_dir}/.git")
    message(FATAL_ERROR "BHI260AP dependency is not a Git checkout. ${bosch_help}")
endif()
execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${bosch_dir}" rev-parse HEAD
    RESULT_VARIABLE result OUTPUT_VARIABLE revision OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_VARIABLE error)
if(NOT "${result}" STREQUAL "0" OR NOT "${revision}" STREQUAL "${bosch_revision}")
    message(FATAL_ERROR "BHI260AP requires Bosch revision ${bosch_revision}, found '${revision}'. ${bosch_help}\n${error}")
endif()
# Reject staged/unstaged changes to the inputs without touching the index or source files.
execute_process(COMMAND "${GIT_EXECUTABLE}" --no-optional-locks -C "${bosch_dir}" diff --quiet HEAD -- ${bosch_files}
    RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "BHI260AP upstream input files differ from the pinned revision or could not be verified. Restore the unmodified submodule.\n${error}")
endif()
# Firmware is a binary; verify the exact bytes independently of Git filters.
execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${bosch_dir}" hash-object --no-filters "${bosch_firmware}"
    RESULT_VARIABLE result OUTPUT_VARIABLE firmware_blob OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_VARIABLE error)
file(SIZE "${bosch_firmware}" firmware_size)
if(NOT "${result}" STREQUAL "0" OR NOT "${firmware_blob}" STREQUAL "a52c74b660e476300a7068e101ca6b20592d9430" OR NOT firmware_size EQUAL 123696)
    message(FATAL_ERROR "BHI260AP Klio firmware binary verification failed. ${bosch_help}\n${error}")
endif()

message(STATUS "BHI260AP: pinned Bosch ${bosch_revision}, Klio firmware verified; compiling original upstream SensorAPI")
