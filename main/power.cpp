#include "power.h"

#include <M5Unified.h>
#include <esp_attr.h>
#include <esp_log.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>

#include "bus.h"
#include "settings.h"
#include "ui.h"

namespace power {
namespace {
const char *TAG = "power";

// Thresholds for the 1-cell Li-ion of the M5StickS3 (mV).
constexpr int BOOT_MIN_MV = 3500;      // on battery, at boot: below this Wi-Fi peaks brown the stick out
constexpr int BOOT_MIN_USB_MV = 3750;  // on USB the reading is lifted by the charger: 3.65 V browned out
constexpr int CHARGE_RESUME_MV = 3800; // charging-only mode ends here (voltage while charging)
constexpr int LOW_MV = 3500;           // warning
constexpr int EMPTY_MV = 3330;         // under load: switch off cleanly
constexpr int LOAD_COMP_MV = 40;       // sag under the normal ~150 mA load
constexpr int CHARGE_RISE_MV = 120;    // rise above rest voltage while charging

// Survives resets, not power loss: brown-outs in a row.
constexpr uint32_t MAGIC = 0xB0A7B0A7;
RTC_NOINIT_ATTR uint32_t s_magic;
RTC_NOINIT_ATTR uint32_t s_brownouts;

std::mutex s_mu;
State s_st;
float s_filt = 0;
int s_empty_count = 0;

// Rest voltage -> percent, typical small Li-ion cell at room temperature.
int curve(int mv) {
    static const int16_t T[][2] = {{4180, 100}, {4100, 92}, {4000, 81}, {3920, 70}, {3860, 60}, {3810, 50},
                                   {3770, 40},  {3730, 30}, {3690, 20}, {3640, 12}, {3580, 6},  {3500, 2},
                                   {3400, 0}};
    constexpr int N = sizeof(T) / sizeof(T[0]);
    if (mv >= T[0][0]) return 100;
    for (int i = 1; i < N; ++i)
        if (mv >= T[i][0]) return T[i][1] + (mv - T[i][0]) * (T[i - 1][1] - T[i][1]) / (T[i - 1][0] - T[i][0]);
    return 0;
}

int read_mv() {
    // A few samples: the reading jumps with Wi-Fi bursts.
    int sum = 0, n = 0;
    for (int i = 0; i < 5; ++i) {
        int v = M5.Power.getBatteryVoltage();
        if (v > 2000 && v < 5000) { sum += v; ++n; }
        vTaskDelay(pdMS_TO_TICKS(4));
    }
    return n ? sum / n : 0;
}

bool usb_present() {
    m5::M5PM1_Class::pwr_src_t src;
    if (!M5.Power.M5pm1.getPowerSource(&src)) return M5.Power.getVBUSVoltage() > 4000;
    return src & (m5::M5PM1_Class::vin | m5::M5PM1_Class::vinout);
}

std::string volts(int mv) {
    char b[16];
    snprintf(b, sizeof(b), "%.2f", mv / 1000.0);
    return b;
}

[[noreturn]] void switch_off(const char *why) {
    ESP_LOGW(TAG, "Switching off: %s", why);
    settings::save_now();
    vTaskDelay(pdMS_TO_TICKS(3000));
    {
        std::lock_guard<std::recursive_mutex> l(bus::i2c);
        M5.Display.setBrightness(0);
        M5.Power.powerOff();          // the power chip cuts the battery; the power key or USB starts it again
    }
    // Still here (USB plugged in meanwhile, or the chip refused): sleep until reset.
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_deep_sleep_start();
}
}  // namespace

const char *brownout_note() { return s_brownouts ? "просадка питания при старте" : ""; }

void boot_check() {
    esp_reset_reason_t why = esp_reset_reason();
    if (s_magic != MAGIC) { s_magic = MAGIC; s_brownouts = 0; }
    if (why == ESP_RST_BROWNOUT) ++s_brownouts;
    else if (why == ESP_RST_POWERON || why == ESP_RST_SW || why == ESP_RST_DEEPSLEEP) s_brownouts = 0;

    std::unique_lock<std::recursive_mutex> l(bus::i2c);
    int mv = read_mv();
    bool usb = usb_present();
    l.unlock();
    ESP_LOGI(TAG, "Battery %d mV, USB %d, brown-outs in a row %lu", mv, usb, (unsigned long)s_brownouts);
    bool en = settings::en();
    if (mv == 0) return;   // no reading: do not lock the user out

    if (!usb && (mv < BOOT_MIN_MV || s_brownouts > 0)) {
        ui::power_screen(en ? "Charge me" : "Зарядите", en ? "battery " + volts(mv) + " V" : "батарея " + volts(mv) + " В",
                         en ? "connect USB, then press the power key" : "подключите USB и нажмите кнопку питания", 0, 60);
        s_brownouts = 0;
        switch_off("battery empty at boot");
    }
    if (usb && (mv < BOOT_MIN_USB_MV || s_brownouts >= 1)) {
        // Charging only: no Wi-Fi, no sensor, dim screen, until the cell can carry the load.
        ESP_LOGW(TAG, "Charging-only mode");
        int64_t t0 = esp_timer_get_time();
        while (true) {
            l.lock();
            mv = read_mv();
            usb = usb_present();
            bool chg = M5.Power.isCharging();
            l.unlock();
            int pct = curve(mv - CHARGE_RISE_MV);
            int mins = int((esp_timer_get_time() - t0) / 60000000);
            ui::power_screen(en ? "Charging" : "Заряжаю", volts(mv) + (en ? " V  " : " В  ") + std::to_string(pct) + "%",
                             en ? "starts by itself when charged" : "включусь сам, когда зарядится", pct, 40);
            if (!usb) switch_off("USB removed while the battery is empty");
            ESP_LOGI(TAG, "Charging-only: %d mV, %d min, USB %d, charging %d", mv, mins, usb, int(chg));
            if (mv >= CHARGE_RESUME_MV + 100 || (mv >= CHARGE_RESUME_MV && mins >= 10)) break;
            vTaskDelay(pdMS_TO_TICKS(5000));
        }
        s_brownouts = 0;
        ESP_LOGI(TAG, "Battery recovered (%d mV), restarting", mv);
        esp_restart();
    }
}

void poll() {   // bus::i2c is held by the caller
    int mv = read_mv();
    bool usb = usb_present();
    bool chg = M5.Power.isCharging();
    std::lock_guard<std::mutex> l(s_mu);
    State &s = s_st;
    if (mv > 0) s_filt = s_filt <= 0 || std::fabs(mv - s_filt) > 300 ? mv : s_filt * 0.7f + mv * 0.3f;
    s.mv = int(s_filt + 0.5f);
    s.usb = usb;
    s.charging = chg;
    int pct = -1;
    if (s.mv > 0) {
        if (usb && !chg && s.mv > 4050) pct = 100;                 // full, on USB
        else if (usb) pct = std::min(99, curve(s.mv - CHARGE_RISE_MV));
        else pct = curve(s.mv + LOAD_COMP_MV);
    }
    // On battery the level only goes down (load changes make the voltage wobble).
    if (!usb && s.pct >= 0 && pct > s.pct && pct < s.pct + 8) pct = s.pct;
    s.pct = pct;
    s.low = !usb && s.mv > 0 && s.mv < LOW_MV;
    if (!usb && s.mv > 0 && mv < EMPTY_MV) ++s_empty_count;
    else s_empty_count = 0;
    if (s_empty_count >= 3 && !s.shutting_down) {   // 15 s below the limit
        s.shutting_down = true;
        bool en = settings::en();
        int v = s.mv;
        // Leave the bus and the lock before the slow part.
        xTaskCreate(
            [](void *arg) {
                bool en = reinterpret_cast<intptr_t>(arg) & 1;
                int v = int(reinterpret_cast<intptr_t>(arg) >> 1);
                ui::power_screen(en ? "Battery empty" : "Батарея разряжена", en ? "switching off" : "выключаюсь",
                                 (en ? "settings saved, " : "настройки сохранены, ") + volts(v) + (en ? " V" : " В"), 0,
                                 60);
                switch_off("battery empty");
            },
            "pwroff", 4096, reinterpret_cast<void *>((intptr_t(v) << 1) | (en ? 1 : 0)), 10, nullptr);
    }
}

State state() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_st;
}
}  // namespace power
