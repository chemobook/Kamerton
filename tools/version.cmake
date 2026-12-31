# The firmware version: one rule for the image header and for what the device shows and reports.
# Release: the first VIBRO_VERSION in main/config.h. A test build (-DKMTN_MAG_BOOT_TEST=ON) adds "-test",
# a release candidate (-DKMTN_BUILD_TAG=-c1) adds its tag, as main/config.h does for VIBRO_VERSION.
# The header version (esp_app_desc) is what /api/state reports as upd_failed after a rollback, so it must be the
# version the device itself reports: otherwise the page takes a rolled-back candidate for a success.
# CMakeLists.txt includes this file; tests/run.sh runs it (cmake -P) and compares with main/config.h.
file(READ "${CMAKE_CURRENT_LIST_DIR}/../main/config.h" _kmtn_config_h)
string(REGEX MATCH "define[ \t]+VIBRO_VERSION[ \t]+\"([^\"]+)\"" _kmtn_ver_line "${_kmtn_config_h}")
if(NOT CMAKE_MATCH_1)
    message(FATAL_ERROR "VIBRO_VERSION not found in main/config.h")
endif()
set(KMTN_VERSION "${CMAKE_MATCH_1}")
if(KMTN_MAG_BOOT_TEST)
    string(APPEND KMTN_VERSION "-test")
elseif(KMTN_BUILD_TAG)
    string(APPEND KMTN_VERSION "${KMTN_BUILD_TAG}")
endif()
if(CMAKE_SCRIPT_MODE_FILE)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${KMTN_VERSION}")
endif()
