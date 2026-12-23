#include "idle.h"

#include <driver/temperature_sensor.h>
#include <esp_log.h>
#include <esp_pm.h>
#include <esp_timer.h>

#include <algorithm>
#include <atomic>

#include "acq.h"
#include "board.h"
#include "bridge_mode.h"
#include "guide.h"
#include "net.h"
#include "web.h"
#include "settings.h"

namespace idle {
namespace {
const char *TAG = "idle";
std::atomic<int64_t> s_last{0};       // last use, us
std::atomic<int64_t> s_real{0};       // last real use (buttons, commands, the page opened), us
std::atomic<int64_t> s_since{0};
std::atomic<bool> s_deep{false};
constexpr int64_t DEEP_AFTER_US = 3LL * 60000000;     // standby this long, then deep standby ...
constexpr int64_t QUIET_US = 5LL * 60000000;          // ... if nobody asked the web server for this long, and nobody is connected      // when standby began, us (0 = not in standby)
temperature_sensor_handle_t s_ts = nullptr;
bool s_ts_tried = false;
float s_before = -1000;               // chip temperature when standby began

void cpu(int mhz, int min_mhz = 0) {
    esp_pm_config_t c = {};
    c.max_freq_mhz = mhz;
    c.min_freq_mhz = min_mhz ? min_mhz : mhz;
    c.light_sleep_enable = false;
    esp_err_t e = esp_pm_configure(&c);
    if (e != ESP_OK) ESP_LOGW(TAG, "cpu %d MHz: %s", mhz, esp_err_to_name(e));
}

void enter(int64_t now) {
    s_before = chip_c();
    s_since = now;
    acq::pause(true);
    cpu(80);
    ESP_LOGI(TAG, "standby on, chip %.1f C", double(s_before));
}

void leave(int64_t now) {
    float t = chip_c();
    cpu(240);
    if (s_deep) { net::sleep(false); s_deep = false; ESP_LOGI(TAG, "deep standby off after %lld s", (long long)((now - s_since) / 1000000)); }
    acq::pause(false);
    ESP_LOGI(TAG, "standby off after %lld s, chip %.1f C (was %.1f C)", (long long)((now - s_since) / 1000000), double(t), double(s_before));
    s_since = 0;
    s_last = now;
    s_real = now;
}
}  // namespace

void touch() { int64_t n = esp_timer_get_time(); s_real = n; s_last = n; }
void keepalive() {
    int64_t n = esp_timer_get_time();
    if (active() || !s_real.load() || n - s_real.load() > 15LL * 60000000) return;
    s_last = n;
}
int64_t since_use_us() { return esp_timer_get_time() - s_real.load(); }
bool deep() { return s_deep.load(); }
bool active() { return s_since.load() != 0; }
int64_t standby_ms() { int64_t s = s_since.load(); return s ? (esp_timer_get_time() - s) / 1000 : 0; }

float chip_c() {
    if (!s_ts && !s_ts_tried) {
        s_ts_tried = true;
        temperature_sensor_config_t c = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
        if (temperature_sensor_install(&c, &s_ts) != ESP_OK || temperature_sensor_enable(s_ts) != ESP_OK) s_ts = nullptr;
    }
    float v;
    return s_ts && temperature_sensor_get_celsius(s_ts, &v) == ESP_OK ? v : -1000.f;
}

void tick(bool busy) {
    int64_t now = esp_timer_get_time();
    if (!s_last) s_last = now;
    uint8_t min = settings::get().idle_min;
    bool on = active();
    if constexpr (board::CARDPUTER) return;   // the Cardputer watches the network: it does not sleep
    if (bridge::mode()) {   // the Bridge mode: a long continuous measurement, never standby or deep standby
        if (on) leave(now);
        s_last = now;
        return;
    }
    if (on && (min == 0 || s_last.load() > s_since.load())) { leave(now); return; }
    if (on) {
        static int64_t logged = 0;
        if (now - logged > 60000000) { logged = now; ESP_LOGI(TAG, "standby %lld s, chip %.1f C", (long long)((now - s_since) / 1000000), double(chip_c())); }
        if (!s_deep && guide::state().step != guide::COUNT && guide::state().step != guide::MEASURE && now - s_since.load() > DEEP_AFTER_US && web::clients() == 0 && net::ap_stations() == 0 &&
            now - std::max<int64_t>(web::last_request_us(), 0) > QUIET_US && net::sleep(true)) {
            // The radio is off (the biggest source of heat). The screen is switched off by the UI. Only now the slowest clock:
            // 40 MHz is the crystal; the chip falls to it by itself when nothing needs more (80 is the highest of this step).
            s_deep = true;
            cpu(80, 40);
            ESP_LOGI(TAG, "deep standby on, chip %.1f C", double(chip_c()));
        }
        return;
    }
    if (busy || min == 0) { s_last = now; return; }
    if (now - s_last.load() > int64_t(min) * 60000000) enter(now);
}
}  // namespace idle
