#include "input.h"

#include <M5Unified.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "analysis.h"
#include "bus.h"
#include "config.h"
#include "settings.h"
#include "ui.h"

namespace input {
namespace {
const char *TAG = "input";

void task(void *) {
    int64_t batt_at = 0;
    M5.BtnA.setHoldThresh(cfg::HOLD_MS);
    M5.BtnB.setHoldThresh(cfg::HOLD_MS);
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(10));
        bool a_click, a_hold, b_click, b_hold;
        {
            std::lock_guard<std::recursive_mutex> l(bus::i2c);
            M5.update();
            int64_t now = esp_timer_get_time();
            if (now - batt_at > 5000000) {   // the only place the power chip is polled
                batt_at = now;
                bus::battery = M5.Power.getBatteryLevel();
                bus::charging = M5.Power.isCharging() == m5::Power_Class::is_charging;
            }
            a_click = M5.BtnA.wasClicked();
            a_hold = M5.BtnA.wasHold();
            b_click = M5.BtnB.wasClicked();
            b_hold = M5.BtnB.wasHold();
        }
        if (a_click) {
            bool f = !analysis::frozen();
            analysis::freeze(f);
            ui::toast(settings::en() ? (f ? "Paused" : "Measuring") : (f ? "Пауза" : "Измерение"));
        }
        if (a_hold) {
            analysis::freeze(false);
            analysis::restart();
            ui::toast(settings::en() ? "Averaging reset" : "Усреднение сброшено");
        }
        if (b_click) ui::page_step(1);
        if (b_hold) ui::page_step(-1);
    }
}
}  // namespace

void start() {
    if (xTaskCreatePinnedToCore(task, "input", 4096, nullptr, 5, nullptr, 1) != pdPASS)
        ESP_LOGE(TAG, "No memory for input");
}
}  // namespace input
