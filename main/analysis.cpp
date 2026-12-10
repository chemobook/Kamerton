#include "analysis.h"

#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>

#include "acq.h"
#include "config.h"
#include "settings.h"
#include "sigcheck.h"

namespace analysis {
namespace {
const char *TAG = "analysis";

std::mutex s_mu;
Result s_res;
std::atomic<uint32_t> s_seq{0};
std::atomic<bool> s_frozen{false}, s_restart{false}, s_idle{false}, s_released{false};
float *s_block = nullptr;   // lent to the Cardputer's sound meter while idle

// Background, guarded by s_bg_mu.
std::mutex s_bg_mu;
std::vector<float> s_bg[3];        // energy per bin, g^2
std::vector<double> s_bg_acc[3];
float s_bg_df = 0, s_bg_secs = 0, s_bg_target = 0, s_bg_got = 0;
int s_bg_count = 0;
bool s_bg_rec = false, s_bg_sub = false;
float s_enbw = 1.5f;

Zone zone_of(float v, float ab, float bc, float cd) {
    if (v < ab) return ZONE_A;
    if (v < bc) return ZONE_B;
    if (v < cd) return ZONE_C;
    return ZONE_D;
}

// Vibration norm of the active pump (its passport): zone limits, mm/s RMS.
//   p1 / p2   ISO 10816-7 (rotodynamic pumps), category I (critical duty) / II (general),
//             limits by motor power up to and above 200 kW;
//   g1r g1f g2r g2f   ISO 10816-3 (= 20816-3), group 1 (> 300 kW) / 2 (15-300 kW),
//             rigid / flexible support (for gear and screw pumps: 10816-7 does not cover them);
//   auto      centrifugal and other: p2; gear and screw: g1r/g2r by kW;
//   u         a unit (not a pump): ISO 10816-1 by power, classes I / II / III; a rough guide;
//   set       the limits typed in the settings.
struct Norm { const char *name; float ab, bc, cd; };
Norm iso_norm(const std::string &code, uint8_t type, float kw) {
    std::string c = code.empty() ? "auto" : code;
    if (c == "auto") {
        bool displacement = type == machine::PUMP_GEAR || type == machine::PUMP_SCREW;
        c = displacement ? (kw > 300 ? "g1r" : "g2r") : "p2";
    }
    if (c == "u" && kw > 0) return kw <= 15 ? Norm{"10816-1 I", 0.71f, 1.8f, 4.5f} : kw <= 75 ? Norm{"10816-1 II", 1.12f, 2.8f, 7.1f} : Norm{"10816-1 III", 1.8f, 4.5f, 11.2f};
    const bool big = kw > 200;
    if (c == "p1") return big ? Norm{"10816-7 I >200kW", 3.5f, 5.0f, 7.6f} : Norm{"10816-7 I", 2.5f, 4.0f, 6.6f};
    if (c == "p2") return big ? Norm{"10816-7 II >200kW", 4.2f, 6.1f, 9.5f} : Norm{"10816-7 II", 3.2f, 5.1f, 8.5f};
    if (c == "g1r") return {"10816-3 G1 rigid", 2.3f, 4.5f, 7.1f};
    if (c == "g1f") return {"10816-3 G1 flexible", 3.5f, 7.1f, 11.0f};
    if (c == "g2r") return {"10816-3 G2 rigid", 1.4f, 2.8f, 4.5f};
    if (c == "g2f") return {"10816-3 G2 flexible", 2.3f, 4.5f, 7.1f};
    return {"", 0, 0, 0};          // "set": the settings
}

// ---------- pump profile and ship from the JSON the web page wrote ----------
double jnum(cJSON *o, const char *k, double def = 0) {
    cJSON *v = cJSON_GetObjectItem(o, k);
    if (cJSON_IsNumber(v) && std::isfinite(v->valuedouble)) return v->valuedouble;
    if (cJSON_IsString(v) && v->valuestring[0]) return atof(v->valuestring);
    return def;
}

machine::Engine engine_of(cJSON *o) {
    machine::Engine e;
    if (!cJSON_IsObject(o)) return e;
    e.rpm = float(std::clamp(jnum(o, "rpm"), 0.0, 5000.0));
    e.cyl = int(std::clamp(jnum(o, "cyl"), 0.0, 24.0));
    e.stroke = jnum(o, "st", 4) == 2 ? 2 : 4;
    return e;
}

Norm s_norm = {"", 0, 0, 0};     // task-local: the active pump's norm
bool s_vert = false;              // task-local: the active pump has a vertical shaft

void load_machine(machine::Pump &p, machine::Vessel &v) {
    p = machine::Pump();
    v = machine::Vessel();
    s_norm = {"", 0, 0, 0};       // no pump profile: the limits from the settings
    s_vert = false;
    std::string ps = settings::profiles(), vs = settings::vessel();
    cJSON *arr = cJSON_Parse(ps.c_str());
    cJSON *act = nullptr, *it;
    if (cJSON_IsArray(arr)) {
        cJSON_ArrayForEach(it, arr) {
            if (cJSON_IsTrue(cJSON_GetObjectItem(it, "active"))) { act = it; break; }
        }
    }
    if (act) {
        cJSON *vs = cJSON_GetObjectItem(act, "vshaft");
        s_vert = cJSON_IsTrue(vs) || (cJSON_IsNumber(vs) && vs->valuedouble == 1);
        cJSON *au = cJSON_GetObjectItem(act, "auto");
        p.all_auto = au ? cJSON_IsTrue(au) : false;
        p.type = uint8_t(std::clamp(jnum(act, "type"), 0.0, 3.0));
        p.kw = float(std::clamp(jnum(act, "kw"), 0.0, 10000.0));
        int m = int(jnum(act, "mains"));
        p.mains = m == 50 || m == 60 ? m : 0;
        p.poles = int(std::clamp(jnum(act, "poles"), 0.0, 48.0));
        int dr = int(jnum(act, "drive"));
        p.drive = dr == machine::DRIVE_MAINS || dr == machine::DRIVE_VFD ? uint8_t(dr) : uint8_t(machine::DRIVE_AUTO);
        p.rpm_nom = float(std::clamp(jnum(act, "nom"), 0.0, 30000.0));
        p.rpm_man = float(std::clamp(jnum(act, "man"), 0.0, 30000.0));
        p.blades = int(std::clamp(jnum(act, "blades"), 0.0, 64.0));
        p.z1 = int(std::clamp(jnum(act, "z1"), 0.0, 200.0));
        p.z2 = int(std::clamp(jnum(act, "z2"), 0.0, 200.0));
        cJSON *brg = cJSON_GetObjectItem(act, "brg");
        p.bearing_auto = !cJSON_IsString(brg) || !strcmp(brg->valuestring, "auto");
        p.bpfo = float(jnum(act, "bpfo"));
        p.bpfi = float(jnum(act, "bpfi"));
        p.bsf = float(jnum(act, "bsf"));
        p.ftf = float(jnum(act, "ftf"));
        if (p.bearing_auto) p.bpfo = p.bpfi = p.bsf = p.ftf = 0;
        // The norm is read even in "all auto": type and kW are still in the profile.
        cJSON *iso = cJSON_GetObjectItem(act, "iso");
        s_norm = iso_norm(cJSON_IsString(iso) ? iso->valuestring : "auto",
                          uint8_t(std::clamp(jnum(act, "type"), 0.0, 3.0)), float(std::clamp(jnum(act, "kw"), 0.0, 10000.0)));
    }
    cJSON_Delete(arr);
    cJSON *o = cJSON_Parse(vs.c_str());
    if (cJSON_IsObject(o)) {
        int m = int(jnum(o, "mains"));
        v.mains = m == 50 || m == 60 ? m : 0;
        v.me = engine_of(cJSON_GetObjectItem(o, "me"));
        cJSON *dg = cJSON_GetObjectItem(o, "dg");
        if (cJSON_IsArray(dg))
            for (int i = 0; i < 3 && i < cJSON_GetArraySize(dg); ++i) v.dg[i] = engine_of(cJSON_GetArrayItem(dg, i));
        v.shaft_rpm = float(std::clamp(jnum(o, "sh_rpm"), 0.0, 3000.0));
        v.shaft_ratio = float(std::clamp(jnum(o, "sh_ratio"), 0.0, 100.0));
        v.prop_blades = int(std::clamp(jnum(o, "prop"), 0.0, 12.0));
    }
    cJSON_Delete(o);
}

void task(void *) {
    dsp::Analyzer an;
    machine::Tracker tracker;
    machine::Pump pump;
    machine::Vessel vessel;
    float *block = static_cast<float *>(heap_caps_malloc(cfg::MAX_FFT * 3 * sizeof(float), board::big_caps()));
    s_block = block;
    // Reference-sensor buffers only when two sensors run (on the Cardputer they may not fit).
    float *refraw = nullptr, *refgrid = nullptr;
    if (!block) {
        ESP_LOGE(TAG, "No memory for the analysis buffers");
        vTaskDelete(nullptr);
    }
    uint32_t sess_main = 0, sess_ref = 0, rev = 0, mrev = 0;
    int mch = -1;
    uint64_t next = 0;
    int64_t ref_wait_since = 0;
    Config c = settings::get();
    acq::Status st;
    bool configured = false;
    int over_hold = 0;             // blocks left until an overload has gone from the averages
    std::vector<float> e_raw[3], e_eff[3], gam[3];
    float grav[3] = {};            // gravity: block means, smoothed over a few blocks
    bool have_grav = false;

    while (true) try {
        vTaskDelay(pdMS_TO_TICKS(20));
        if (s_idle) {   // the Cardputer's sound meter runs: nothing grows here meanwhile
            s_released = true;
            continue;
        }
        if (s_released.exchange(false)) rev = 0;   // start afresh: the old blocks are stale
        if (settings::machine_revision() != mrev) {
            mrev = settings::machine_revision();
            load_machine(pump, vessel);
            tracker.reset();
        }
        int want_ch = acq::main_ch();
        bool want_dual = acq::dual() && want_ch == acq::CH_EXT;
        if (settings::revision() != rev || want_ch != mch || acq::session(want_ch) != sess_main ||
            (want_dual && acq::session(acq::CH_INT) != sess_ref) || s_restart.exchange(false)) {
            rev = settings::revision();
            c = settings::get();
            if (want_ch != mch) tracker.reset();
            mch = want_ch;
            sess_main = acq::session(mch);
            sess_ref = acq::session(acq::CH_INT);
            st = acq::status(mch);
            configured = st.running;
            if (configured) {
                an.configure(c.fft_n, acq::rate(mch), c.f_lo, c.f_hi, c.hf_lo, st.info.bandwidth_hz, c.averages);
                an.reset();
                have_grav = false;
                over_hold = 0;
                next = acq::head(mch);
                std::lock_guard<std::mutex> l(s_bg_mu);
                s_enbw = an.enbw();
            }
        }
        if (!configured) {
            st = acq::status(mch);
            if (st.running) {
                rev = 0;                      // sensor came up: configure next round
            } else if (!s_frozen) {           // no sensor: the last figures must not pass for a measurement
                std::lock_guard<std::mutex> l(s_mu);
                if (s_res.seq) s_res = Result(), ++s_seq;
            }
            continue;
        }
        const int n = an.n();
        uint64_t head = acq::head(mch);
        if (head < next + n) {
            if (!acq::status(mch).running) configured = false;
            continue;
        }
        if (head - next > uint64_t(cfg::RING_FRAMES / 2)) next = head - n;   // far behind: jump
        // Reference sensor on the same time grid (cubic interpolation).
        const float *ref = nullptr;
        if (want_dual && !refraw) {
            refraw = static_cast<float *>(heap_caps_malloc((cfg::MAX_FFT * 11 / 10 + 16) * 3 * sizeof(float), board::big_caps()));
            refgrid = static_cast<float *>(heap_caps_malloc(cfg::MAX_FFT * 3 * sizeof(float), board::big_caps()));
            if (!refraw || !refgrid) {
                ESP_LOGW(TAG, "No memory for the reference sensor: one sensor only");
                heap_caps_free(refraw), heap_caps_free(refgrid);
                refraw = refgrid = nullptr;
            }
        }
        if (want_dual && refraw) {
            double t0, t1, p0, p1;
            if (acq::frame_time(mch, next, t0) && acq::frame_time(mch, next + n - 1, t1) &&
                acq::frame_at(acq::CH_INT, t0, p0) && acq::frame_at(acq::CH_INT, t1, p1) && p0 > 4) {
                int64_t first = int64_t(std::floor(p0)) - 2, last = int64_t(std::ceil(p1)) + 3;
                int cnt = int(last - first);
                uint64_t rh = acq::head(acq::CH_INT);
                if (last > int64_t(rh)) {
                    // Reference not read yet (its FIFO is polled less often): wait a little.
                    int64_t now = esp_timer_get_time();
                    if (!ref_wait_since) ref_wait_since = now;
                    if (now - ref_wait_since < 300000) continue;
                } else if (cnt > 0 && cnt <= cfg::MAX_FFT * 11 / 10 + 16 &&
                           acq::copy(acq::CH_INT, uint64_t(first), cnt, refraw, sess_ref)) {
                    dsp::resample3(refraw, cnt, p0 - double(first), (p1 - p0) / double(n - 1), refgrid, n);
                    ref = refgrid;
                }
            }
        }
        ref_wait_since = 0;
        if (!acq::copy(mch, next, n, block, sess_main)) {
            next = acq::head(mch) - std::min<uint64_t>(acq::head(mch), n);
            continue;
        }
        next += n / 2;                         // 50 % overlap
        if (sigcheck::constant(block, n)) continue;   // the sensor hangs: acq.cpp restarts it
        if (sigcheck::overloaded(block, n, sigcheck::clip_level(st.info.range_g, st.info.lsb_mg))) over_hold = 2 * c.averages;
        else if (over_hold > 0) --over_hold;
        {
            // Gravity for the directions: the block mean, smoothed (the ship's rolling averages out).
            double sum[3] = {0, 0, 0};
            for (int i = 0; i < n; ++i)
                for (int a = 0; a < 3; ++a) sum[a] += block[3 * i + a];
            const float k = have_grav ? 0.3f : 1.0f;
            for (int a = 0; a < 3; ++a) grav[a] += k * (float(sum[a] / n) - grav[a]);
            have_grav = true;
        }
        // Follow the measured sample rate (it settles during the first seconds).
        float r = acq::rate(mch);
        if (std::fabs(r - an.df() * n) > 0.5f)
            an.configure(n, r, c.f_lo, c.f_hi, c.hf_lo, st.info.bandwidth_hz, c.averages);
        an.add_block(block, ref);

        const int nb = an.bins();
        for (int a = 0; a < 3; ++a) {
            e_raw[a].resize(nb);
            e_eff[a].resize(nb);
            an.energy(a, e_raw[a].data());
            e_eff[a] = e_raw[a];
        }
        // Background: record (mean of the averaged spectra) and subtract.
        bool bg_sub = false, bg_match = false, bg_have = false;
        {
            std::lock_guard<std::mutex> l(s_bg_mu);
            if (s_bg_rec) {
                if (s_bg_acc[2].size() != size_t(nb)) {
                    for (auto &v : s_bg_acc) v.assign(nb, 0.0);
                    s_bg_count = 0;
                    s_bg_got = 0;
                }
                for (int a = 0; a < 3; ++a)
                    for (int k = 0; k < nb; ++k) s_bg_acc[a][k] += e_raw[a][k];
                ++s_bg_count;
                s_bg_got += 0.5f * n / r;
                if (s_bg_got >= s_bg_target) {
                    for (int a = 0; a < 3; ++a) {
                        s_bg[a].resize(nb);
                        for (int k = 0; k < nb; ++k) s_bg[a][k] = float(s_bg_acc[a][k] / s_bg_count);
                        s_bg_acc[a].clear();
                    }
                    s_bg_df = an.df();
                    s_bg_secs = s_bg_got;
                    s_bg_rec = false;
                    ESP_LOGI(TAG, "Background recorded: %.1f s, %d spectra", s_bg_secs, s_bg_count);
                }
            }
            bg_have = !s_bg[2].empty();
            bg_match = bg_have && s_bg[2].size() == size_t(nb) && std::fabs(s_bg_df - an.df()) < 0.01f * an.df();
            bg_sub = s_bg_sub && bg_match;
            if (bg_sub)
                for (int a = 0; a < 3; ++a)
                    for (int k = 0; k < nb; ++k) e_eff[a][k] = std::max(0.0f, e_eff[a][k] - s_bg[a][k]);
        }
        bool dual = an.has_ref() && want_dual;
        if (dual) {
            for (int a = 0; a < 3; ++a) {
                gam[a].resize(nb);
                an.coherence(a, gam[a].data());
                for (int k = 0; k < nb; ++k) e_eff[a][k] *= 1.0f - gam[a][k];
            }
        }
        if (s_frozen) continue;

        Result res;
        res.seq = s_seq + 1;
        res.time_us = esp_timer_get_time();
        res.rate = r;
        res.df = an.df();
        res.n = n;
        res.f_lo = c.f_lo;
        res.f_hi = an.f_hi();
        res.hf_lo = c.hf_lo;
        res.enbw = an.enbw();
        res.averages = std::min(an.blocks(), int(c.averages));
        res.main_ch = mch;
        res.dual = dual;
        res.coh_blocks = an.ref_blocks();
        for (int a = 0; a < 3; ++a) res.axis[a] = an.axis(a);
        for (int a = 0; a < 3; ++a) res.grav[a] = grav[a];
        if (have_grav) res.ori = orient::solve(grav, c.shaft, s_vert);
        if (c.axis < 3) {
            res.worst = c.axis;
        } else {
            // ISO 10816 judges the zone by the radial directions; axial only when gravity is not seen.
            res.worst = -1;
            for (int a = 0; a < 3; ++a) {
                if (res.ori.known && !orient::radial(res.ori.role[a])) continue;
                if (res.worst < 0 || res.axis[a].v_rms_mms > res.axis[res.worst].v_rms_mms) res.worst = a;
            }
            if (res.worst < 0) res.worst = 0;
        }
        res.v_rms = res.axis[res.worst].v_rms_mms;
        if (s_norm.ab > 0) {
            res.iso_ab = s_norm.ab; res.iso_bc = s_norm.bc; res.iso_cd = s_norm.cd; res.iso_name = s_norm.name;
        } else {
            res.iso_ab = c.zone_ab; res.iso_bc = c.zone_bc; res.iso_cd = c.zone_cd; res.iso_name = "set";
        }
        res.zone = zone_of(res.v_rms, res.iso_ab, res.iso_bc, res.iso_cd);
        res.overload = over_hold > 0;
        if (res.overload && res.zone != ZONE_D) res.zone = ZONE_NONE;
        res.bg_have = bg_have;
        res.bg_sub = bg_sub;
        res.bg_match = bg_match;
        for (int a = 0; a < 3; ++a)
            res.v_eff[a] = dsp::band_metrics(e_eff[a].data(), nb, an.df(), c.f_lo, an.f_hi(), c.hf_lo, an.enbw()).v_rms_mms;

        machine::Input in;
        for (int a = 0; a < 3; ++a) in.e[a] = e_eff[a].data();
        in.bins = nb;
        in.df = an.df();
        in.f_lo = c.f_lo;
        in.f_hi = an.f_hi();
        in.hf_lo = c.hf_lo;
        in.enbw = an.enbw();
        in.head = res.worst;
        res.mo = tracker.update(pump, vessel, in);

        for (int a = 0; a < 3; ++a) {
            res.spectrum[a].resize(nb);
            an.spectrum(a, res.spectrum[a].data());
        }
        if (dual) {
            for (int a = 0; a < 3; ++a) {
                res.coh[a] = gam[a];
                res.clean[a].resize(nb);
                for (int k = 0; k < nb; ++k) res.clean[a][k] = res.spectrum[a][k] * std::sqrt(1.0f - res.coh[a][k]);
            }
            if (res.mo.rpm_hz > 0) {
                int k = int(std::lround(res.mo.rpm_hz / an.df()));
                for (int j = std::max(1, k - 1); j <= std::min(nb - 1, k + 1); ++j)
                    res.coh_1x = std::max(res.coh_1x, res.coh[res.worst][j]);
            }
        }
        {
            std::lock_guard<std::mutex> l(s_mu);
            s_res = std::move(res);
        }
        ++s_seq;
    } catch (const std::bad_alloc &) {
        // Open pages took the memory (the Cardputer): skip this result instead of restarting the device.
        ESP_LOGW(TAG, "Not enough memory for a result: skipped");
        rev = 0;   // the arrays may be half-sized: set them up again
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
}  // namespace

void start() {
    // Core 0 next to Wi-Fi, below it in priority: the math may wait, sampling may not.
    if (xTaskCreatePinnedToCoreWithCaps(task, "analysis", 10240, nullptr, 4, nullptr, 0, board::big_caps()) != pdPASS)
        ESP_LOGE(TAG, "No memory for the analysis task");
}

std::vector<uint8_t> spectrum_packet() {
    std::lock_guard<std::mutex> l(s_mu);
    const Result &r = s_res;
    if (!r.seq || r.spectrum[0].empty()) return {};
    size_t bins = r.spectrum[0].size();
    int count = r.dual && r.clean[0].size() == bins && r.coh[0].size() == bins ? 9 : 3;
    size_t size = 16 + bins * count * 4;
    // Little memory left (the Cardputer while the screens change): skip this one, the next comes in a second.
    if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < size + 8192 && !board::HAS_PSRAM) return {};
    std::vector<uint8_t> b(size);
    b[0] = 'S';
    b[1] = uint8_t(count);
    uint16_t nb = uint16_t(bins);
    uint32_t seq = r.seq;
    memcpy(&b[2], &nb, 2);
    memcpy(&b[4], &r.df, 4);
    memcpy(&b[8], &r.rate, 4);
    memcpy(&b[12], &seq, 4);
    for (int a = 0; a < 3; ++a) memcpy(b.data() + 16 + a * bins * 4, r.spectrum[a].data(), bins * 4);
    if (count == 9)
        for (int a = 0; a < 3; ++a) {
            memcpy(b.data() + 16 + (3 + a) * bins * 4, r.clean[a].data(), bins * 4);
            memcpy(b.data() + 16 + (6 + a) * bins * 4, r.coh[a].data(), bins * 4);
        }
    return b;
}

float line_velocity(float hz) {
    std::lock_guard<std::mutex> l(s_mu);
    const Result &r = s_res;
    if (hz <= 0 || r.df <= 0 || r.spectrum[0].empty()) return -1;
    int k0 = int(std::lround(hz / r.df));
    float best = 0;
    for (int a = 0; a < 3; ++a) {
        const auto &sp = r.spectrum[a];
        for (int k = std::max(1, k0 - 2); k <= k0 + 2 && k < int(sp.size()); ++k)
            best = std::max(best, sp[k] * 9806.65f / (2 * float(M_PI) * k * r.df));
    }
    return best;
}

Result latest(bool with_spectrum) {
    std::lock_guard<std::mutex> l(s_mu);
    if (with_spectrum) return s_res;
    Result r;
    r.seq = s_res.seq;
    r.time_us = s_res.time_us;
    r.rate = s_res.rate;
    r.df = s_res.df;
    r.f_lo = s_res.f_lo;
    r.f_hi = s_res.f_hi;
    r.hf_lo = s_res.hf_lo;
    r.enbw = s_res.enbw;
    r.n = s_res.n;
    r.averages = s_res.averages;
    r.main_ch = s_res.main_ch;
    r.dual = s_res.dual;
    for (int a = 0; a < 3; ++a) {
        r.axis[a] = s_res.axis[a];
        r.v_eff[a] = s_res.v_eff[a];
    }
    r.worst = s_res.worst;
    r.ori = s_res.ori;
    for (int a = 0; a < 3; ++a) r.grav[a] = s_res.grav[a];
    r.v_rms = s_res.v_rms;
    r.zone = s_res.zone;
    r.overload = s_res.overload;
    r.iso_ab = s_res.iso_ab;
    r.iso_bc = s_res.iso_bc;
    r.iso_cd = s_res.iso_cd;
    r.iso_name = s_res.iso_name;
    r.bg_have = s_res.bg_have;
    r.bg_sub = s_res.bg_sub;
    r.bg_match = s_res.bg_match;
    r.coh_1x = s_res.coh_1x;
    r.coh_blocks = s_res.coh_blocks;
    r.mo = s_res.mo;
    r.mo.skip.clear();
    return r;
}

uint32_t seq() { return s_seq; }
void freeze(bool on) { s_frozen = on; }
void idle(bool on) { s_idle = on; }
bool released() { return s_released || !board::HAS_VIBRO; }   // no analysis: nothing to wait for
float *borrow(size_t floats) { return s_released && floats <= size_t(cfg::MAX_FFT) * 3 ? s_block : nullptr; }
bool frozen() { return s_frozen; }
void restart() { s_restart = true; }

const char *zone_name(Zone z) {
    switch (z) {
    case ZONE_A: return "A";
    case ZONE_B: return "B";
    case ZONE_C: return "C";
    case ZONE_D: return "D";
    default: return "-";
    }
}

void bg_record(float seconds) {
    std::lock_guard<std::mutex> l(s_bg_mu);
    s_bg_target = std::clamp(seconds, 2.0f, 120.0f);
    s_bg_got = 0;
    s_bg_count = 0;
    for (auto &v : s_bg_acc) v.clear();
    s_bg_rec = true;
}

void bg_clear() {
    std::lock_guard<std::mutex> l(s_bg_mu);
    for (auto &v : s_bg) v.clear();
    s_bg_rec = false;
    s_bg_secs = 0;
}

void bg_subtract(bool on) {
    std::lock_guard<std::mutex> l(s_bg_mu);
    s_bg_sub = on;
}

BgInfo bg_info() {
    BgInfo b;
    Result r = latest(false);
    std::lock_guard<std::mutex> l(s_bg_mu);
    b.have = !s_bg[0].empty();
    b.recording = s_bg_rec;
    b.sub = s_bg_sub;
    b.seconds = s_bg_secs;
    b.progress = s_bg_rec && s_bg_target > 0 ? std::min(1.0f, s_bg_got / s_bg_target) : 0;
    b.df = s_bg_df;
    b.bins = int(s_bg[0].size());
    b.match = b.have && r.seq && std::fabs(r.df - s_bg_df) < 0.01f * r.df && b.bins == r.n / 2 + 1;
    return b;
}

bool bg_get(std::vector<float> line[3], float &df, float &seconds) {
    std::lock_guard<std::mutex> l(s_bg_mu);
    if (s_bg[0].empty()) return false;
    for (int a = 0; a < 3; ++a) {
        line[a].resize(s_bg[a].size());
        for (size_t k = 0; k < s_bg[a].size(); ++k) line[a][k] = std::sqrt(s_bg[a][k] * s_enbw);
    }
    df = s_bg_df;
    seconds = s_bg_secs;
    return true;
}

bool bg_put(const std::vector<float> line[3], float df, float seconds) {
    size_t nb = line[0].size();
    if (nb < 257 || nb > size_t(cfg::MAX_FFT / 2 + 1) || line[1].size() != nb || line[2].size() != nb || !(df > 0))
        return false;
    std::lock_guard<std::mutex> l(s_bg_mu);
    for (int a = 0; a < 3; ++a) {
        s_bg[a].resize(nb);
        for (size_t k = 0; k < nb; ++k) {
            float v = std::isfinite(line[a][k]) ? std::max(0.0f, line[a][k]) : 0.0f;
            s_bg[a][k] = v * v / s_enbw;
        }
    }
    s_bg_df = df;
    s_bg_secs = seconds;
    s_bg_rec = false;
    return true;
}
}  // namespace analysis
