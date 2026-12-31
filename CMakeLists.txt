cmake_minimum_required(VERSION 3.16)

# Vibroscope for M5StickS3: vibration measurement (pump bearings) with live
# charts on a phone. Plain ESP-IDF v5.5.x.
# One source of the version: main/config.h (VIBRO_VERSION), with the tag of a candidate or test build (tools/version.cmake).
# The app's description (esp_app_desc) and the firmware name in the update manifest come from PROJECT_VER, so they
# always match what the device reports, candidates included.
include("${CMAKE_CURRENT_SOURCE_DIR}/tools/version.cmake")
set(PROJECT_VER "${KMTN_VERSION}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(kamerton)

# M5GFX 0.3.1 includes esp_psram.h without declaring the component.
idf_component_get_property(m5gfx_lib m5stack__m5gfx COMPONENT_LIB)
target_link_libraries(${m5gfx_lib} PUBLIC idf::esp_psram)
