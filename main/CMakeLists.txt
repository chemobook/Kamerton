idf_component_register(
    SRCS
        "main.cpp"
        "log_ring.cpp"
        "settings.cpp"
        "safe_boot.cpp"
        "power.cpp"
        "net.cpp"
        "sensor_bmi270.cpp"
        "sensor_lis3dsh.cpp"
        "acq.cpp"
        "dsp.cpp"
        "machine.cpp"
        "analysis.cpp"
        "input.cpp"
        "keyboard.cpp"
        "tacho.cpp"
        "soundtest.cpp"
        "soundmeter.cpp" "bridge.cpp"
        "sdcard.cpp"
        "ui.cpp"
        "web.cpp"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "web/index.html" "web/i18n.js"
    EMBED_FILES "web/uplot.js.gz" "web/uplot.css.gz" "web/icon.png"
    REQUIRES
        m5unified m5gfx
        esp_wifi esp_netif esp_event nvs_flash esp_http_server
        app_update esp_timer json lwip espcoredump mdns esp_driver_spi esp_driver_gpio esp_driver_usb_serial_jtag esp_driver_rmt fatfs sdmmc esp_driver_sdspi
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)

# One source tree, several devices: idf.py -DVIBRO_BOARD=cardputer ... builds for the Cardputer ADV.
if(VIBRO_BOARD STREQUAL "cardputer")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BOARD_CARDPUTER=1)
endif()
