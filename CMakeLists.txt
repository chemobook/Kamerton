cmake_minimum_required(VERSION 3.16)

# Vibroscope for M5StickS3: vibration measurement (pump bearings) with live
# charts on a phone. Plain ESP-IDF v5.5.x.
# One source of the version: main/config.h (VIBRO_VERSION). The app's description (esp_app_desc) and the
# firmware name in the update manifest come from PROJECT_VER, so they always match what the device reports.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/main/config.h" VIBRO_CONFIG_H)
string(REGEX MATCH "define[ \t]+VIBRO_VERSION[ \t]+\"([^\"]+)\"" _VIBRO_VER_LINE "${VIBRO_CONFIG_H}")
if(NOT CMAKE_MATCH_1)
    message(FATAL_ERROR "VIBRO_VERSION not found in main/config.h")
endif()
set(PROJECT_VER "${CMAKE_MATCH_1}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(kamerton)

# M5GFX 0.3.1 includes esp_psram.h without declaring the component.
idf_component_get_property(m5gfx_lib m5stack__m5gfx COMPONENT_LIB)
target_link_libraries(${m5gfx_lib} PUBLIC idf::esp_psram)
