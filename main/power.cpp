#include "power.h"

#include <M5Unified.h>
#include <driver/usb_serial_jtag.h>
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
#include "config.h"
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
constexpr int CHARGE_RISE_MV = 30;     // rise above rest voltage while charging (measured on the stick: charge off
                                       // drops 3810 -> 3786 mV; 120 made a half-charged cell look nearly empty)

// Survives resets, not power loss: brown-outs in a row.
constexpr uint32_t MAGIC = 0xB0A7B0A7;
RTC_NOINIT_ATTR uint32_t s_magic;
RTC_NOINIT_ATTR uint32_t s_brownouts;

std::mutex s_mu;
State s_st;
float s_filt = 0;
int s_empty_count = 0;
int s_unplug_cap = -1;        // level when USB was pulled out
int64_t s_unplug_at = 0;
constexpr int64_t SETTLE_US = 30LL * 60 * 1000000;   // the cell settles after charging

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
#if defined(BOARD_CARDPUTER)
    // No power chip: a USB host is seen by the USB-serial block, a plain charger is not.
    // The voltage tells the rest: on a charger it sits well above what the cell gives on its own.
    return usb_serial_jtag_is_connected() || M5.Power.getBatteryVoltage() > 4250;
#endif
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

[[noreturn]] void shutdown(const char *why) { switch_off(why); }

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
        // The voltage under charge jumps (the charger pulses, power banks switch off at a
        // low current), so the screen shows a slow, filtered level that only goes up.
        ESP_LOGW(TAG, "Charging-only mode");
        int64_t t0 = esp_timer_get_time(), last_draw = 0, usb_gone_at = 0;
        int win[15] = {}, wn = 0, toggles = 0, shown_pct = -1;
        bool last_chg = true;
        float filt = 0;
        int64_t toggle_window = t0;
        while (true) {
            l.lock();
            int raw = read_mv();
            usb = usb_present();
            bool chg = M5.Power.isCharging() == m5::Power_Class::is_charging;
            l.unlock();
            int64_t now = esp_timer_get_time();
            if (raw > 0) win[wn++ % 15] = raw;
            int n = std::min(wn, 15);
            int sorted[15];
            for (int i = 0; i < n; ++i) {   // insertion sort, n <= 15
                int v = win[i], j = i;
                for (; j > 0 && sorted[j - 1] > v; --j) sorted[j] = sorted[j - 1];
                sorted[j] = v;
            }
            int med = n ? sorted[n / 2] : 0;
            filt = filt <= 0 ? med : filt + (med - filt) * (1.0f / 30);   // ~30 s time constant at 1 sample/s
            mv = int(filt + 0.5f);
            if (chg != last_chg) { ++toggles; last_chg = chg; }
            if (now - toggle_window > 60000000) { toggle_window = now; toggles = toggles / 2; }
            int pct = curve(mv - CHARGE_RISE_MV);
            shown_pct = std::max(shown_pct, pct);                           // only goes up while charging
            int mins = int((now - t0) / 60000000);
            if (!usb) {
                if (!usb_gone_at) usb_gone_at = now;
                if (now - usb_gone_at > 10000000) switch_off("USB removed while the battery is empty");
            } else {
                usb_gone_at = 0;
            }
            if (now - last_draw >= 2000000) {
                last_draw = now;
                std::string hint = !usb ? (en ? "no power from USB" : "нет питания от USB")
                                 : toggles >= 6 ? (en ? "charging keeps stopping: try a charger" : "зарядка прерывается: попробуйте зарядник")
                                 : (en ? "starts by itself when charged" : "включусь сам, когда зарядится");
                ui::power_screen((en ? "Charging " : "Заряжается ") + std::to_string(shown_pct) + "%",
                                 volts(mv) + (en ? " V" : " В"), hint, shown_pct, 40);
                ESP_LOGI(TAG, "Charging-only: %d mV (raw %d), %d%%, %d min, USB %d, charging %d, toggles %d", mv, raw,
                         shown_pct, mins, usb, int(chg), toggles);
            }
            if (wn >= 30 && (mv >= CHARGE_RESUME_MV + 100 || (mv >= CHARGE_RESUME_MV && mins >= 10))) break;
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        s_brownouts = 0;
        ESP_LOGI(TAG, "Battery recovered (%d mV), restarting", mv);
        esp_restart();
    }
}

void poll() {   // bus::i2c is held by the caller
    int mv = read_mv();
    bool usb_now = usb_present();
    bool chg_now = board::HAS_PMIC ? M5.Power.isCharging() == m5::Power_Class::is_charging : usb_now;
    std::lock_guard<std::mutex> l(s_mu);
    State &s = s_st;
    // USB / charging state changes only after two equal readings in a row (10 s).
    static bool usb_prev = usb_now, chg_prev = chg_now;
    bool usb = usb_now == usb_prev ? usb_now : s.usb;
    bool chg = chg_now == chg_prev ? chg_now : s.charging;
    usb_prev = usb_now;
    chg_prev = chg_now;
    bool plugged = usb != s.usb;
    if (plugged && !usb) {   // just unplugged: remember what charging showed
        s_unplug_cap = s.pct;
        s_unplug_at = esp_timer_get_time();
    }
    if (usb) s_unplug_cap = -1;
    // Slow filter (~1 min at a reading every 5 s); restart it when USB is plugged or pulled.
    if (mv > 0) s_filt = s_filt <= 0 || plugged ? mv : s_filt + (mv - s_filt) * 0.08f;
    s.mv = int(s_filt + 0.5f);
    s.usb = usb;
    s.charging = chg;
    int pct = -1;
    if (s.mv > 0) {
        if (usb && !chg && s.mv > 4050) pct = 100;                 // full, on USB
        else if (usb) pct = std::min(99, curve(s.mv - CHARGE_RISE_MV));
        else pct = curve(s.mv + LOAD_COMP_MV);
    }
    // On battery the level only goes down, on USB only up (the voltage wobbles with the load
    // and with the charger); a big jump (plugging in, pulling out) is taken as it is.
    if (!plugged && s.pct >= 0 && pct >= 0 && std::abs(pct - s.pct) < 10) pct = usb ? std::max(pct, s.pct) : std::min(pct, s.pct);
    // Right after charging the voltage is lifted and sinks for many minutes: the
    // level would show more than charging did, then slide down. Not above the
    // level at unplugging until the cell has settled.
    if (!usb && pct >= 0 && s_unplug_cap >= 0) {
        if (esp_timer_get_time() - s_unplug_at < SETTLE_US) pct = std::min(pct, s_unplug_cap);
        else s_unplug_cap = -1;
    }
    s.pct = pct;
    {
        static int n = 0;
        if (n++ % 12 == 0)   // every minute
            ESP_LOGI(TAG, "poll: raw %d, filt %d mV, VBUS %d, usb %d, charging %d, pct %d, unplug cap %d", mv, s.mv,
                     int(M5.Power.getVBUSVoltage()), int(usb), int(chg), pct, s_unplug_cap);
    }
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
