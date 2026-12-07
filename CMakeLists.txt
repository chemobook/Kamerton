cmake_minimum_required(VERSION 3.16)

# Vibroscope for M5StickS3: vibration measurement (pump bearings) with live
# charts on a phone. Plain ESP-IDF v5.5.x, same base as Anna 2.
set(PROJECT_VER "0.2.1")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(vibroscope)

# M5GFX 0.3.0 includes esp_psram.h without declaring the component.
idf_component_get_property(m5gfx_lib m5stack__m5gfx COMPONENT_LIB)
target_link_libraries(${m5gfx_lib} PUBLIC idf::esp_psram)
