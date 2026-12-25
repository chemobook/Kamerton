#include "acq.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>

#include "config.h"
#include "safe_boot.h"
#include "settings.h"
#include "sigcheck.h"

namespace acq {
namespace {
const char *TAG = "acq";

struct Chan {
    cfg::RingSample *ring = nullptr;        // RING_FRAMES * 3 samples (float, or int16 on boards without PSRAM)
    std::atomic<uint64_t> head{0};
    std::atomic<uint32_t> session{0};
    std::atomic<float> rate{0};
    std::atomic<bool> enabled{false};
    Status st;                              // guarded by s_mu
    // frame -> time map: t(i) = t_a + (i - i_a) / rate (guarded by s_mu)
    double t_a = 0;
    uint64_t i_a = 0;
    bool timed = false;
    // task-local
    std::unique_ptr<sensor::Driver> drv;
    int64_t t0 = 0, retry_at = 0, next_poll = 0;
    sigcheck::Watch watch;
    uint64_t f0 = 0;
    // Frames produced over host seconds (see sensor::Driver::clock): window start, and whether the rate now comes from it
    bool sc_have = false, rate_exact = false;
    double sc_t0 = 0;
    uint64_t sc_f0 = 0;
};

Chan s_ch[CH_COUNT];

// One frame into / out of the ring: as is (floats), or scaled to int16.
inline void put(cfg::RingSample *dst, const float *src) {
    if constexpr (std::is_same_v<cfg::RingSample, float>) {
        memcpy(dst, src, 3 * sizeof(float));
    } else {
        for (int k = 0; k < 3; ++k) {
            float v = src[k] / cfg::RING_LSB_G;
            dst[k] = cfg::RingSample(v > 32767.f ? 32767 : v < -32767.f ? -32767 : lrintf(v));
        }
    }
}
inline void get(float *dst, const cfg::RingSample *src, size_t frames) {
    if constexpr (std::is_same_v<cfg::RingSample, float>) {
        memcpy(dst, src, frames * 3 * sizeof(float));
    } else {
        for (size_t i = 0; i < frames * 3; ++i) dst[i] = float(src[i]) * cfg::RING_LSB_G;
    }
}
std::mutex s_mu;                            // guards Status strings and the time maps
std::atomic<uint8_t> s_mode{SENSOR_BMI270};
std::atomic<bool> s_paused{false};

// Fields whose change needs a sensor restart.
bool same_sensor(const Config &a, const Config &b) {
    return a.range_g == b.range_g && a.pin_sck == b.pin_sck && a.pin_mosi == b.pin_mosi && a.pin_miso == b.pin_miso &&
           a.pin_cs == b.pin_cs;
}

void set_error(Chan &c, const std::string &e) {
    std::lock_guard<std::mutex> l(s_mu);
    c.st.running = false;
    c.st.error = e;
    c.timed = false;
}

void stop(Chan &c, const char *why) {
    if (c.drv) {
        c.drv->end();
        c.drv.reset();
    }
    set_error(c, why);
    c.retry_at = 0;
}

void poll_channel(int idx, const Config &cur, float *buf, int chunk, int64_t now) {
    Chan &c = s_ch[idx];
    if (!c.drv) {
        if (now < c.retry_at) return;
        if (!c.ring) {
            c.ring = static_cast<cfg::RingSample *>(heap_caps_calloc(size_t(cfg::RING_FRAMES) * 3, sizeof(cfg::RingSample), board::big_caps()));
            if (!c.ring) {
                set_error(c, "нет памяти");
                c.retry_at = now + 10000000;
                return;
            }
        }
        c.drv = idx == CH_EXT ? sensor::make_lis3dsh() : sensor::make_bmi270();
        std::string err;
        if (!c.drv->begin(cur, err)) {
            c.drv->end();
            c.drv.reset();
            set_error(c, err);
            c.retry_at = now + 3000000;    // try again in 3 s (cable plugged in later...)
            return;
        }
        sensor::Info inf = c.drv->info();
        c.rate = inf.rate_hz;
        ++c.session;
        {
            std::lock_guard<std::mutex> l(s_mu);
            // "Running" comes with the first live data (below): a sensor that hangs is restarted again and
            // again, and must not look well in between.
            std::string err0 = c.st.error;
            c.st = Status();
            c.st.error = err0;
            c.st.info = inf;
            c.st.rate = inf.rate_hz;
            c.st.session = c.session;
            c.timed = false;
        }
        c.t0 = 0;
        c.sc_have = c.rate_exact = false;
        c.next_poll = now;
        c.watch.start(now);
        return;
    }
    if (now < c.next_poll) return;
    c.next_poll = now + int64_t(c.drv->info().poll_ms) * 1000 - 500;

    bool over = false;
    int n = c.drv->read(buf, chunk, over);
    int64_t t_read = esp_timer_get_time();
    if (n < 0) {
        ESP_LOGW(TAG, "sensor %d read failed, restarting it", idx);
        stop(c, "датчик не отвечает");
        c.retry_at = now + 1000000;
        return;
    }
    // An unplugged or hung sensor may keep answering "no new data", or the same numbers for ever: at 0 mm/s
    // the machine would look perfect.
    c.watch.feed(buf, n, now);
    if (c.watch.stuck(now)) {
        ESP_LOGW(TAG, "sensor %d gives no live data, restarting it", idx);
        stop(c, "датчик не отвечает");
        c.retry_at = now + 1000000;
        return;
    }
    if (over) {
        std::lock_guard<std::mutex> l(s_mu);
        ++c.st.overflows;
        c.t0 = 0;                           // lost samples: restart the rate window
        c.sc_have = false;
        c.timed = false;                    // and the time map
    }
    uint64_t h = c.head.load();
    for (int i = 0; i < n; ++i) put(c.ring + ((h + i) % cfg::RING_FRAMES) * 3, buf + i * 3);
    c.head.store(h + n);

    // Measured rate: frames / time over a growing window (accuracy improves
    // the longer it runs; the sensor clock is typically +-1 %).
    if (c.t0 == 0) {
        c.t0 = now;
        c.f0 = h + n;
    } else if (now - c.t0 > 3000000) {
        float r = float(double(h + n - c.f0) * 1e6 / double(now - c.t0));
        float nominal = c.drv->info().rate_hz;
        if (r > nominal * 0.8f && r < nominal * 1.2f && !c.rate_exact) c.rate = r;
        if (now - c.t0 > 120000000LL) { c.t0 = now; c.f0 = h + n; }   // follow slow drift
    }
    // Rate from the frames the sensor had produced at the moment of looking, over the ESP32's crystal: no polling jitter, good
    // after a second or two. It takes over from the estimate above once it has a window; that one stays as the fallback.
    {
        double ss;
        uint64_t sf;
        if (!over && c.drv->clock(ss, sf)) {
            if (!c.sc_have) {
                c.sc_have = true, c.sc_t0 = ss, c.sc_f0 = sf;
            } else if (ss - c.sc_t0 > 1.5) {
                float r = float(double(sf - c.sc_f0) / (ss - c.sc_t0));
                float nominal = c.drv->info().rate_hz;
                if (r > nominal * 0.95f && r < nominal * 1.05f) c.rate = r, c.rate_exact = true;
                if (ss - c.sc_t0 > 120.0) c.sc_t0 = ss, c.sc_f0 = sf;   // follow slow drift
            }
        }
    }
    std::lock_guard<std::mutex> l(s_mu);
    c.st.rate_exact = c.rate_exact;
    if (!c.st.running && c.watch.alive()) {
        c.st.running = true;
        c.st.error.clear();
    }
    c.st.frames += n;
    c.st.rate = c.rate;
    // Time map: the newest frame was sampled just before the read. The
    // estimate is smoothed (FIFO reads jitter by a frame or so).
    if (n > 0) {
        uint64_t last = h + n - 1;
        double per = 1e6 / double(c.rate.load());
        if (!c.timed) {
            c.t_a = double(t_read);
            c.i_a = last;
            c.timed = true;
        } else {
            double pred = c.t_a + double(int64_t(last - c.i_a)) * per;
            c.t_a = pred + 0.02 * (double(t_read) - pred);
            c.i_a = last;
        }
    }
}

void task(void *) {
    constexpr int CHUNK = 400;              // frames per read call (250 ms at 1600 Hz)
    float *buf = static_cast<float *>(heap_caps_malloc(CHUNK * 3 * sizeof(float), MALLOC_CAP_INTERNAL));
    Config cur = settings::get();
    uint32_t rev = 0;
    TickType_t wake = xTaskGetTickCount();

    while (true) {
        // LIS3DSH FIFO holds 20 ms: tick every 2 ms while it is in use.
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(s_ch[CH_EXT].enabled ? 2 : 10));
        int64_t now = esp_timer_get_time();

        if (s_paused) {   // standby: the sensors are off; they start again by themselves after
            for (auto &ch : s_ch) if (ch.drv) stop(ch, "ожидание");
            for (auto &ch : s_ch) { ch.retry_at = 0; }
            vTaskDelay(pdMS_TO_TICKS(200));
            wake = xTaskGetTickCount();
            continue;
        }
        if (settings::revision() != rev) {
            rev = settings::revision();
            Config c = settings::get();
            if (!same_sensor(c, cur)) {
                for (auto &ch : s_ch) if (ch.drv) stop(ch, "перезапуск датчика");
            }
            cur = c;
            s_mode = cur.sensor;
            bool ext = cur.sensor == SENSOR_LIS3DSH || cur.sensor == SENSOR_BOTH;
            if (!ext && s_ch[CH_EXT].drv) stop(s_ch[CH_EXT], "не выбран");
            if (!ext) set_error(s_ch[CH_EXT], "не выбран");
            s_ch[CH_EXT].enabled = ext;
            s_ch[CH_INT].enabled = true;
            wake = xTaskGetTickCount();
        }
        for (int i = 0; i < CH_COUNT; ++i)
            if (s_ch[i].enabled) poll_channel(i, cur, buf, CHUNK, now);
    }
}
}  // namespace

void start() {
    for (auto &c : s_ch) {
        c.st.error = "запуск…";
    }
    if (safe_boot::safe_mode()) {
        set_error(s_ch[CH_INT], "безопасный режим");
        return;
    }
    // Without PSRAM the ring needs one big block: take it now, before Wi-Fi splits the heap.
    if (!board::HAS_PSRAM)
        s_ch[CH_INT].ring = static_cast<cfg::RingSample *>(heap_caps_calloc(size_t(cfg::RING_FRAMES) * 3, sizeof(cfg::RingSample), board::big_caps()));
    // Core 1, high priority: sampling must not wait for Wi-Fi or the screen.
    if (xTaskCreatePinnedToCore(task, "acq", 6144, nullptr, 10, nullptr, 1) != pdPASS)
        ESP_LOGE(TAG, "No memory for the acquisition task");
}

void pause(bool on) { s_paused = on; }

Status status(int ch) {
    std::lock_guard<std::mutex> l(s_mu);
    return s_ch[ch].st;
}

uint64_t head(int ch) { return s_ch[ch].head.load(); }
uint32_t session(int ch) { return s_ch[ch].session.load(); }
float rate(int ch) { return s_ch[ch].rate.load(); }

bool copy(int ch, uint64_t from, int n, float *out, uint32_t session) {
    Chan &c = s_ch[ch];
    if (!c.ring || n <= 0 || n > cfg::RING_FRAMES) return false;
    uint64_t h = c.head.load();
    if (from + n > h || h - from > uint64_t(cfg::RING_FRAMES)) return false;
    size_t start = from % cfg::RING_FRAMES;
    size_t first = std::min<size_t>(n, cfg::RING_FRAMES - start);
    get(out, c.ring + start * 3, first);
    if (first < size_t(n)) get(out + first * 3, c.ring, n - first);
    // The writer may have lapped us while copying.
    h = c.head.load();
    if (h - from > uint64_t(cfg::RING_FRAMES) - 64) return false;
    return session == c.session.load();
}

bool frame_time(int ch, uint64_t frame, double &t_us) {
    std::lock_guard<std::mutex> l(s_mu);
    const Chan &c = s_ch[ch];
    if (!c.timed || !c.st.running) return false;
    t_us = c.t_a + double(int64_t(frame - c.i_a)) * 1e6 / double(c.rate.load());
    return true;
}

bool frame_at(int ch, double t_us, double &frame) {
    std::lock_guard<std::mutex> l(s_mu);
    const Chan &c = s_ch[ch];
    if (!c.timed || !c.st.running) return false;
    frame = double(c.i_a) + (t_us - c.t_a) * double(c.rate.load()) / 1e6;
    return true;
}

int main_ch() {
    uint8_t m = s_mode;
    if ((m == SENSOR_LIS3DSH || m == SENSOR_BOTH) && s_ch[CH_EXT].session.load() && status(CH_EXT).running) return CH_EXT;
    return CH_INT;
}

bool dual() {
    return s_mode == SENSOR_BOTH && status(CH_EXT).running && status(CH_INT).running;
}

std::string notice() {
    uint8_t m = s_mode;
    if (m == SENSOR_BMI270) return "";
    Status e = status(CH_EXT);
    if (!e.running) return (e.error.empty() ? std::string("LIS3DSH не найден") : e.error) + ": работаю на встроенном";
    if (m == SENSOR_BOTH && !status(CH_INT).running) return "встроенный не работает: без подавления";
    return "";
}
}  // namespace acq
