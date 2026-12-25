#include "idle.h"
#include "idle_policy.h"

#include <driver/temperature_sensor.h>
#include <esp_log.h>
#include <esp_pm.h>
#include <esp_timer.h>
#include <sys/time.h>

#include <M5Unified.h>

#include <algorithm>
#include <atomic>

#include "acq.h"
#include "board.h"
#include "bus.h"
#include "bridge_mode.h"
#include "guide.h"
#include "net.h"
#include "web.h"
#include "power.h"
#include "settings.h"

// Without action (no press, no command from the phone, no measurement): after STANDBY_AFTER_S the standby screen,
// after POWEROFF_AFTER_S in all the stick switches itself off, so that it does not sit warm and run the battery to zero.
constexpr int STANDBY_AFTER_S = 300;
constexpr int POWEROFF_AFTER_S = 600;
// On USB (charging). true: the power chip is told to switch off, like on the battery. false: a light stub instead (screen asleep,
// radio off, 40..80 MHz; any button brings everything back). What the chip does with USB plugged in is not known from its driver:
// this is for the first test on the stick; change it here after.
constexpr bool USB_POWEROFF = false;

namespace idle {
namespace {
const char *TAG = "idle";
std::atomic<int64_t> s_last{0};       // last use, us
std::atomic<int64_t> s_real{0};       // last real use (buttons, commands, the page opened), us
std::atomic<int64_t> s_since{0};      // when standby began, us (0 = not in standby)
std::atomic<int64_t> s_bact{0};       // last press of the side button in standby: it moves the switch-off, but does not wake
std::atomic<bool> s_deep{false};
std::atomic<int> s_tip{0};
std::atomic<int64_t> s_tip_t{0};
std::atomic<uint32_t> s_tip_seq{0};
constexpr int64_t TIP_US = 20000000;
constexpr int64_t EPOCH_MIN = 1700000000, EPOCH_MAX = 4100000000;   // Nov 2023 .. 2099: anything else is not a clock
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

time_t utc_epoch(const tm &g) {   // no timegm in this C library: days from the civil date
    int y = g.tm_year + 1900, m = g.tm_mon + 1;
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + g.tm_mday - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long days = long(era) * 146097 + doe - 719468;
    return time_t(days * 86400L + g.tm_hour * 3600L + g.tm_min * 60L + g.tm_sec);
}

void enter(int64_t now) {
    s_tip = 0;
    s_tip_t = now;
    ++s_tip_seq;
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
    if (active() || !keepalive_ok(s_real.load(), n, power::state().usb, chip_c())) return;
    s_last = n;
}
int tip(int n) {
    int64_t now = esp_timer_get_time(), t = s_tip_t.load();
    if (n <= 0) return 0;
    if (!t) { s_tip_t = now; return s_tip.load() % n; }
    if (now - t >= TIP_US) {
        int64_t steps = (now - t) / TIP_US;
        s_tip += int(steps);
        s_tip_t = t + steps * TIP_US;
        ++s_tip_seq;
    }
    return s_tip.load() % n;
}
void next_tip() {
    ++s_tip;
    s_tip_t = esp_timer_get_time();
    ++s_tip_seq;
}
uint32_t tip_seq() { return s_tip_seq.load(); }

bool time_known() { return time(nullptr) > EPOCH_MIN; }
bool local_time(struct tm &t) {
    time_t n = time(nullptr);
    if (n <= EPOCH_MIN) return false;
    localtime_r(&n, &t);
    return true;
}
void set_time(int64_t epoch) {
    if (epoch < EPOCH_MIN || epoch > EPOCH_MAX) return;
    int64_t d = epoch - time(nullptr);
    if (time_known() && d > -3 && d < 3) return;   // right already: no jumps, no needless writes
    timeval tv = {time_t(epoch), 0};
    settimeofday(&tv, nullptr);
    ESP_LOGI(TAG, "clock set from the phone: %lld", (long long)epoch);
    if constexpr (!board::CARDPUTER) {
        std::lock_guard<std::recursive_mutex> l(bus::i2c);
        if (M5.Rtc.isEnabled()) {   // the RTC keeps UTC
            time_t e = time_t(epoch);
            tm g;
            gmtime_r(&e, &g);
            M5.Rtc.setDateTime(&g);
        }
    }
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
    if constexpr (!board::CARDPUTER) {
        static bool rtc_tried = false;   // after a restart the RTC (if it has the time) gives the clock back
        if (!rtc_tried && now > 3000000) {
            rtc_tried = true;
            std::lock_guard<std::recursive_mutex> l(bus::i2c);
            m5::rtc_datetime_t dt;
            if (!time_known() && M5.Rtc.isEnabled() && !M5.Rtc.getVoltLow() && M5.Rtc.getDateTime(&dt) && dt.date.year >= 2024) {
                tm g = {};
                g.tm_year = dt.date.year - 1900, g.tm_mon = dt.date.month - 1, g.tm_mday = dt.date.date;
                g.tm_hour = dt.time.hours, g.tm_min = dt.time.minutes, g.tm_sec = dt.time.seconds;
                timeval tv = {utc_epoch(g), 0};
                settimeofday(&tv, nullptr);
                ESP_LOGI(TAG, "clock from the RTC: %lld", (long long)tv.tv_sec);
            } else {
                ESP_LOGI(TAG, "RTC: %s", M5.Rtc.isEnabled() ? "no valid time" : "none");
            }
        }
    }
    bool on = active();
    if constexpr (board::CARDPUTER) return;   // the Cardputer watches the network: it does not sleep
    if (bridge::mode()) {   // the Bridge mode: a long continuous measurement, never standby or deep standby
        if (on) leave(now);
        s_last = now;
        return;
    }
    if (on && s_last.load() > s_since.load()) { leave(now); return; }   // a real use: the big button, a command from the phone
    if (on) {
        static int64_t logged = 0;
        if (now - logged > 60000000) { logged = now; ESP_LOGI(TAG, "standby %lld s, chip %.1f C", (long long)((now - s_since) / 1000000), double(chip_c())); }
        if (busy) { s_bact = now; return; }   // a measurement, a recording or an update started: no switching off
        int64_t quiet = now - std::max(s_last.load(), s_bact.load());
        if (!s_deep && quiet > int64_t(POWEROFF_AFTER_S) * 1000000) {
            if (!power::state().usb || USB_POWEROFF) {
                ESP_LOGI(TAG, "switching off after %d s without action (usb %d)", POWEROFF_AFTER_S, int(power::state().usb));
                power::shutdown("no action");
            }
            if (net::sleep(true)) {   // on USB: a light stub. The radio is off; the UI puts the screen to sleep
                s_deep = true;
                cpu(80, 40);   // 40 MHz is the crystal: the chip falls to it by itself when nothing needs more
                ESP_LOGI(TAG, "stub on USB: radio and screen off, chip %.1f C", double(chip_c()));
            }
        }
        return;
    }
    if (busy) { s_last = now; return; }
    if (now - s_last.load() > int64_t(STANDBY_AFTER_S) * 1000000) enter(now);
}
void activity() { s_bact = esp_timer_get_time(); }
}  // namespace idle
