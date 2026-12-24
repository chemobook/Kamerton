#include "history.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

#include "analysis.h"
#include "mag.h"
#include "soundmeter.h"

namespace history {
namespace {
const char *TAG = "history";

std::mutex s_mu;
std::atomic<int> s_func{-1};
bool s_ready = false;
MagSec *s_mag = nullptr, *s_mag_out = nullptr;      // rings of SECS records, and the copy for the reader
VibSec *s_vib = nullptr, *s_vib_out = nullptr;
SndSec *s_snd = nullptr, *s_snd_out = nullptr;
uint32_t s_n[NF] = {};                              // seconds recorded since the function was entered
float s_live[NOW_N][3];
uint32_t s_live_n = 0;

template <class T>
T *psram(size_t n) {
    T *p = static_cast<T *>(heap_caps_calloc(n, sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    return p;
}

// n records ending at the newest one, oldest first; seconds before the first one are "no data".
template <class T>
void copy_last(const T *ring, T *out, uint32_t total, int n) {
    n = std::clamp(n, 1, SECS);
    for (int i = 0; i < n; ++i) {
        int64_t t = int64_t(total) - n + i;   // second number
        if (t < 0 || total - t > uint32_t(SECS)) { std::memset(&out[i], 0, sizeof(T)); continue; }
        out[i] = ring[t % SECS];
    }
}

void task(void *) {
    // One second's accumulators.
    float mn[3], mx[3], sum[3];
    int mc = 0;
    float band_sum[NBANDS];
    float dba_sum = 0;
    int bc = 0;
    auto zero = [&] {
        for (int a = 0; a < 3; ++a) mn[a] = 1e9f, mx[a] = -1e9f, sum[a] = 0;
        mc = 0;
        std::fill(band_sum, band_sum + NBANDS, 0.f);
        bc = 0;
        dba_sum = 0;
    };
    zero();
    int prev = -1;
    int64_t t_sec = esp_timer_get_time();
    uint32_t last_seq = 0;
    int64_t t_res = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(50));
        int f = s_func.load();
        int64_t now = esp_timer_get_time();
        if (f != prev) {   // another function: the others' history goes, this one starts from nothing
            std::lock_guard<std::mutex> l(s_mu);
            for (int g = 0; g < NF; ++g)
                if (g != f) s_n[g] = 0;
            if (f == MAG) s_live_n = 0;
            prev = f;
            zero();
            t_sec = now;
        }
        if (f == MAG) {
            mag::State m = mag::state();
            if (!m.found) {   // the sensor is gone: the fast curve starts from nothing when it returns (no zeros are drawn)
                std::lock_guard<std::mutex> l(s_mu);
                s_live_n = 0;
            }
            if (m.enabled && m.found && m.r.valid && !m.r.zeroing) {
                const float v[3] = {m.r.x, m.r.y, m.r.z};
                std::lock_guard<std::mutex> l(s_mu);
                std::memcpy(s_live[s_live_n % NOW_N], v, sizeof v);
                ++s_live_n;
                for (int a = 0; a < 3; ++a) mn[a] = std::min(mn[a], v[a]), mx[a] = std::max(mx[a], v[a]), sum[a] += v[a];
                ++mc;
            }
        } else if (f == SND) {
            soundmeter::State s = soundmeter::state();
            if (s.running) {
                for (int i = 0; i < NBANDS; ++i) band_sum[i] += s.band[i];
                dba_sum += s.dba;
                ++bc;
            }
        }
        if (now - t_sec < 1000000) continue;
        t_sec += 1000000;
        if (now - t_sec > 2000000) t_sec = now;   // fell far behind: do not spin through
        if (f < 0) continue;
        bool ok = false;
        VibSec vs = {};
        if (f == VIB) {
            analysis::Result r = analysis::latest(false);
            // The analysis gives a result about every 1.2 s, so one second in four or five has none of its own: that second
            // took the last result, otherwise the minute graph had a hole there. Stale for 3 s (standby) = no data.
            if (r.seq != last_seq) last_seq = r.seq, t_res = now;
            ok = r.seq != 0 && now - t_res < 3000000;
            for (int a = 0; a < 3; ++a) vs.v[a] = r.v_eff[a];
            vs.ok = ok;
        }
        std::lock_guard<std::mutex> l(s_mu);
        if (f == MAG) {
            MagSec &d = s_mag[s_n[MAG] % SECS];
            d.ok = mc > 0;
            for (int a = 0; a < 3; ++a) d.mn[a] = mc ? mn[a] : 0, d.mx[a] = mc ? mx[a] : 0, d.av[a] = mc ? sum[a] / mc : 0;
            ++s_n[MAG];
        } else if (f == VIB) {
            s_vib[s_n[VIB] % SECS] = vs;
            ++s_n[VIB];
        } else if (f == SND) {
            SndSec &d = s_snd[s_n[SND] % SECS];
            d.ok = bc > 0;
            d.dba2 = bc ? uint8_t(std::clamp(dba_sum / bc * 2.f, 0.f, 255.f)) : 0;
            for (int i = 0; i < NBANDS; ++i) d.db2[i] = bc ? uint8_t(std::clamp(band_sum[i] / bc * 2.f, 0.f, 255.f)) : 0;
            ++s_n[SND];
        }
        zero();
    }
}
}  // namespace

void start() {
    if (!AVAILABLE || s_ready || !board::HAS_PSRAM) return;
    s_mag = psram<MagSec>(SECS), s_mag_out = psram<MagSec>(SECS);
    s_vib = psram<VibSec>(SECS), s_vib_out = psram<VibSec>(SECS);
    s_snd = psram<SndSec>(SECS), s_snd_out = psram<SndSec>(SECS);
    if (!s_mag || !s_mag_out || !s_vib || !s_vib_out || !s_snd || !s_snd_out) { ESP_LOGE(TAG, "no PSRAM for the history"); return; }
    if (xTaskCreate(task, "history", 6144, nullptr, 1, nullptr) != pdPASS) { ESP_LOGE(TAG, "no task"); return; }
    s_ready = true;
}

bool ready() { return s_ready; }
bool tracking(int f) { return s_ready && s_func.load() == f; }
void set_func(int f) { s_func = f; }

int mag_sec(const MagSec *&out, int n) {
    if (!s_ready) return 0;
    std::lock_guard<std::mutex> l(s_mu);
    n = std::clamp(n, 1, SECS);
    copy_last(s_mag, s_mag_out, s_n[MAG], n);
    out = s_mag_out;
    return n;
}
int vib_sec(const VibSec *&out, int n) {
    if (!s_ready) return 0;
    std::lock_guard<std::mutex> l(s_mu);
    n = std::clamp(n, 1, SECS);
    copy_last(s_vib, s_vib_out, s_n[VIB], n);
    out = s_vib_out;
    return n;
}
int snd_sec(const SndSec *&out, int n) {
    if (!s_ready) return 0;
    std::lock_guard<std::mutex> l(s_mu);
    n = std::clamp(n, 1, SECS);
    copy_last(s_snd, s_snd_out, s_n[SND], n);
    out = s_snd_out;
    return n;
}
size_t record_size(int f) { return f == MAG ? 19 : f == VIB ? 7 : f == SND ? size_t(2 + NBANDS) : 0; }
bool pack(int f, int n, int first, int count, uint8_t *out) {
    if (!s_ready || f < 0 || f >= NF || n < 1 || first < 0 || count < 1 || first + count > n) return false;
    std::lock_guard<std::mutex> l(s_mu);
    n = std::min(n, SECS);
    auto at = [&](int i) { int64_t t = int64_t(s_n[f]) - n + (first + i); return (t < 0 || int64_t(s_n[f]) - t > SECS) ? int64_t(-1) : t; };
    auto put16 = [](uint8_t *p, int v) { v = std::clamp(v, -32768, 32767); p[0] = uint8_t(v & 255); p[1] = uint8_t((v >> 8) & 255); };
    for (int i = 0; i < count; ++i) {
        int64_t t = at(i);
        uint8_t *o = out + size_t(i) * record_size(f);
        std::memset(o, 0, record_size(f));
        if (t < 0) continue;
        if (f == MAG) {
            const MagSec &d = s_mag[t % SECS];
            if (!d.ok) continue;
            o[0] = 1;
            for (int a = 0; a < 3; ++a) {
                put16(o + 1 + a * 2, int(std::lround(d.av[a] * 1000)));
                put16(o + 7 + a * 2, int(std::lround(d.mn[a] * 1000)));
                put16(o + 13 + a * 2, int(std::lround(d.mx[a] * 1000)));
            }
        } else if (f == VIB) {
            const VibSec &d = s_vib[t % SECS];
            if (!d.ok) continue;
            o[0] = 1;
            for (int a = 0; a < 3; ++a) { int v = std::clamp(int(std::lround(d.v[a] * 1000)), 0, 65535); o[1 + a * 2] = uint8_t(v & 255); o[2 + a * 2] = uint8_t(v >> 8); }
        } else {
            const SndSec &d = s_snd[t % SECS];
            if (!d.ok) continue;
            o[0] = 1;
            o[1] = d.dba2;
            std::memcpy(o + 2, d.db2, NBANDS);
        }
    }
    return true;
}
int mag_now(float (*out)[3], int n) {
    if (!s_ready) return 0;
    std::lock_guard<std::mutex> l(s_mu);
    n = std::min<int>({n, NOW_N, int(s_live_n)});
    for (int i = 0; i < n; ++i) std::memcpy(out[i], s_live[(s_live_n - n + i) % NOW_N], sizeof(float) * 3);
    return n;
}
}  // namespace history
