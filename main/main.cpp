// Vibroscope for M5StickS3 - vibration of pumps and their bearings, with
// live charts on a phone (web page, no app).
#include <M5Unified.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_system.h>
#include <nvs_flash.h>

#include <cstdlib>
#include <ctime>

#include "acq.h"
#include "analysis.h"
#include "bridge.h"
#include "config.h"
#include "input.h"
#include "log_ring.h"
#include "net.h"
#include "netscan.h"
#include "power.h"
#include "safe_boot.h"
#include "sdcard.h"
#include "records.h"
#include "settings.h"
#include "history.h"
#include "ui.h"
#include "web.h"

static const char *TAG = "main";

#if CONFIG_HEAP_POISONING_COMPREHENSIVE
#include <esp_heap_caps.h>
// Debug builds only: walk the whole heap often, so a corruption is caught
// close to the moment it happens (the log then shows what ran just before).
static void heap_guard(void *) {
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(100));
        if (!heap_caps_check_integrity_all(true)) {
            ESP_LOGE(TAG, "HEAP CORRUPTED");
            abort();
        }
    }
}
#endif


#ifdef KMTN_STRESS
#include <esp_random.h>
#include <vector>
#include "soundmeter.h"
// Night test, no browser: the stick shows the Sound level meter and a task takes the fine-spectrum frames the way the web
// stream does (fine_pending -> buffer -> fine). Half of the rounds wait a random time between the two calls, so that new
// frames come in between and the race that overflowed the buffer is hit at once.
static void stress_fine(void *) {
    vTaskDelay(pdMS_TO_TICKS(8000));
    ui::show_func(2, true);
    uint32_t seq = 0, rounds = 0, got = 0, over = 0;
    while (true) {
        soundmeter::fine_want();
        int nf = soundmeter::fine_pending(seq), lines = soundmeter::fine_lines();
        if (nf > 0) {
            std::vector<uint8_t> b(size_t(8 + nf * (2 + lines)));
            if (rounds & 1) vTaskDelay(pdMS_TO_TICKS(esp_random() % 70));
            int h = 0;
#ifdef KMTN_OLD_FINE
            int n = soundmeter::fine(b.data() + 8, seq, h);
#else
            int n = soundmeter::fine(b.data() + 8, seq, h, nf);
#endif
            if (n > nf) ++over;
            got += uint32_t(n);
        }
        if (++rounds % 600 == 0) ESP_LOGI("stress", "rounds %u frames %u (n>nf %u) free %u KB min %u KB", unsigned(rounds), unsigned(got), unsigned(over),
                                          unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024));
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
#endif

extern "C" void app_main(void) {
    log_ring::init();
    bool safe = safe_boot::begin();

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // Only for a corrupted or foreign NVS layout, unusable for anyone anyway.
        ESP_LOGW(TAG, "NVS unusable (%s), erasing", esp_err_to_name(err));
        nvs_flash_erase();
        nvs_flash_init();
    }
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    settings::load();
    records::begin();                // the manual measurements kept in the NVS
    setenv("TZ", settings::tz().c_str(), 1);
    tzset();

    auto mc = M5.config();
    mc.fallback_board = board::CARDPUTER ? m5::board_t::board_M5CardputerADV : m5::board_t::board_M5StickS3;
    mc.external_display_value = 0;
    mc.pmic_button = false;          // power key keeps its hardware meaning
    // No 5 V boost on Grove/Hat2: the LIS3DSH runs from 3V3 (always on). The boost ran from the
    // battery all the time, drained it and made charging stop and start (0.2.3 and older).
    mc.output_power = false;
    mc.internal_imu = true;          // M5Unified loads the BMI270 config blob; we take over after
    mc.internal_mic = true;          // configured only; the sound level meter starts it on its screen
    mc.internal_spk = false;         // speaker off: it would shake the stick
    mc.clear_display = true;
    M5.begin(mc);
    ESP_LOGI(TAG, "Vibroscope %s, board %d, safe mode %d", VIBRO_VERSION, int(M5.getBoard()), safe);

    power::boot_check();             // empty battery: charge first, before Wi-Fi and the sensor
    ui::start();
    history::start();                // the graph pages' sampler (stick, PSRAM)
    if (!board::HAS_PSRAM) acq::start();   // its sample ring needs a big block before Wi-Fi starts
    sdcard::start();                       // Cardputer: optional microSD, before the sensor uses its bus
    net::start();
    if (board::HAS_PSRAM) acq::start();
    if (!safe && board::HAS_VIBRO) analysis::start();
   
    if (!safe) bridge::start();
      // after the analysis: on the Cardputer that takes the big blocks first
    input::start();
    web::start();
    netscan::start();                      // Cardputer: the Network mode
    ESP_LOGI(TAG, "Started on %s, free internal %u KB (largest block %u KB), PSRAM %u KB", BOARD_NAME,
             unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
             unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
#if CONFIG_HEAP_POISONING_COMPREHENSIVE
    xTaskCreatePinnedToCore(heap_guard, "heapguard", 3072, nullptr, 2, nullptr, 0);
    ESP_LOGW(TAG, "DEBUG BUILD: heap poisoning + integrity checks");
#endif
#ifdef KMTN_STRESS
    xTaskCreatePinnedToCore(stress_fine, "stress", 4096, nullptr, 3, nullptr, 1);
    ESP_LOGW(TAG, "STRESS BUILD: the fine spectrum is taken in a loop, Sound level meter forced");
#endif
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        settings::tick();
        safe_boot::tick();
        // The last resort: with no memory for a whole minute the network is dead and only a restart helps.
        static int starved = 0;
        starved = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < 2048 ? starved + 1 : 0;
        if (starved >= 60) {
            ESP_LOGE(TAG, "No memory for a minute: restarting");
            settings::save_now();
            esp_restart();
        }
    }
}
