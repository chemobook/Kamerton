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
        "ui.cpp"
        "web.cpp"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "web/index.html" "web/i18n.js"
    EMBED_FILES "web/uplot.js.gz" "web/uplot.css.gz"
    REQUIRES
        m5unified m5gfx
        esp_wifi esp_netif esp_event nvs_flash esp_http_server
        app_update esp_timer json lwip espcoredump mdns esp_driver_spi esp_driver_gpio
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
