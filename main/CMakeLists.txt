# The web page and its texts, compressed (the browser unpacks them): the device has to send 4 times less.
set(WEB_GZ)
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    idf_build_get_property(python PYTHON)
    foreach(f index.html i18n.js)
        set(gz ${CMAKE_CURRENT_BINARY_DIR}/${f}.gz)
        add_custom_command(OUTPUT ${gz}
            COMMAND ${python} -c "import gzip,sys; open(sys.argv[2],'wb').write(gzip.compress(open(sys.argv[1],'rb').read(),9,mtime=0))"
                    ${CMAKE_CURRENT_LIST_DIR}/web/${f} ${gz}
            DEPENDS ${CMAKE_CURRENT_LIST_DIR}/web/${f} VERBATIM)
        list(APPEND WEB_GZ ${gz})
    endforeach()
endif()

# The list of network device makers, for the Cardputer's Network mode.
set(OUI)
if(VIBRO_BOARD STREQUAL "cardputer")
    set(OUI "oui.bin")
endif()

idf_component_register(
    SRCS
        "main.cpp"
        "log_ring.cpp"
        "settings.cpp"
        "orient.cpp"
        "guide.cpp"
        "meas.cpp" "records.cpp"
        "netscan.cpp" "oui.cpp"
        "idle.cpp"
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
        "tacho.cpp" "history.cpp"
        "soundtest.cpp"
        "mag.cpp"
        "soundmeter.cpp" "bridge.cpp"
        "sdcard.cpp"
        "ui.cpp"
        "web.cpp" "webauth.cpp"
    INCLUDE_DIRS "."
    EMBED_FILES ${WEB_GZ} "web/uplot.js.gz" "web/uplot.css.gz" "web/icon.png" ${OUI}
    REQUIRES
        m5unified m5gfx
        esp_wifi esp_netif esp_event nvs_flash esp_http_server
        app_update esp_app_format bootloader_support mbedtls esp_timer json lwip espcoredump mdns esp_driver_spi esp_driver_gpio esp_driver_usb_serial_jtag esp_driver_rmt fatfs sdmmc esp_driver_sdspi esp_driver_tsens esp_pm
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)

# One source tree, several devices: idf.py -DVIBRO_BOARD=cardputer ... builds for the Cardputer ADV.
if(VIBRO_BOARD STREQUAL "cardputer")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BOARD_CARDPUTER=1)
endif()

# Test build that walks through the Magnetometer screens by itself: idf.py -DKMTN_MAG_BOOT_TEST=ON ...
if(KMTN_BUILD_TAG)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KMTN_BUILD_TAG="${KMTN_BUILD_TAG}")
endif()
if(KMTN_MAG_BOOT_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KMTN_MAG_BOOT_TEST=1)
endif()
