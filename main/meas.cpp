#include "meas.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace meas {
namespace {
std::mutex s_mu;
State s;
int64_t s_t0 = 0, s_last = 0, s_done_us = 0, s_lost = 0, s_start = 0;
bool s_sat = false;                  // the field sensor was saturated during the run
int s_moves = 0;                      // restarts caused by movement since the start
float s_ref[3];
bool s_have_ref = false;
uint32_t s_seq0 = 0;
double s_sum[CH], s_leq, s_m2, s_m;   // sums; the equivalent level (energy); Welford (mean, M2) of the first channel
constexpr int64_t SETTLE_US = 2000000;   // the first 2 s after the start nothing is judged: the finger that started it from the button is still leaving (it tilts a stick that lies on a table)
constexpr float MOVED_COS = 0.9962f;  // 5 degrees, as in guide.cpp
constexpr int MIN_N = 5;
constexpr int64_t SAMPLE_US = 100000;

void clear_acc() {
    for (auto &x : s_sum) x = 0;
    s_leq = s_m2 = s_m = 0;
    s.n = 0;
    s.sd = s.vmin = s.vmax = s.value = 0;
    for (auto &x : s.mean) x = 0;
    s.flag_a = s.flag_b = false;
    s.extra0 = s.extra1 = 0;
    s.axis_used = -1;
    s.over = false;
    s.r = analysis::Result();
}

void count(int64_t now, Hint h) {   // back to the countdown
    s.step = COUNT;
    s.hint = h;
    s_t0 = now;
    s_have_ref = false;
    clear_acc();
    s.progress = 0;
    s.left = s.count_s;
}

void finish(Step st, Hint h, int64_t now) {
    s.step = st;
    s.hint = h;
    s.progress = st == DONE ? 1.f : s.progress;
    s_done_us = now;
}

void accept(const Input &in) {
    const float x = in.ch[0];
    ++s.n;
    for (int i = 0; i < CH; ++i) s_sum[i] += in.ch[i];
    if (s.sensor == SND) s_leq += std::pow(10.0, x / 10.0);
    double d = x - s_m;
    s_m += d / s.n;
    s_m2 += d * (x - s_m);
    if (s.n == 1) s.vmin = s.vmax = x;
    s.vmin = std::min(s.vmin, x), s.vmax = std::max(s.vmax, x);
    s.flag_a = in.flag_a;
    s.flag_b = s.flag_b || in.flag_b;
    s.extra0 = in.extra0, s.extra1 = in.extra1;
}

void close_scalar(int64_t now) {
    if (s.n < MIN_N) { finish(FAILED, s_sat ? H_SAT : H_NO_DATA, now); return; }
    for (int i = 0; i < CH; ++i) s.mean[i] = float(s_sum[i] / s.n);
    s.value = s.sensor == SND ? float(10.0 * std::log10(s_leq / s.n)) : float(s_m);
    s.sd = s.n > 1 ? float(std::sqrt(s_m2 / (s.n - 1))) : 0.f;
    s.seconds = int(float(now - s_t0) / 1e6f - SKIP_S + 0.5f);
    finish(DONE, H_NONE, now);
}

void close_vib(const analysis::Result &r, int64_t now) {
    s.r = r;
    for (auto &v : s.r.spectrum) v.clear();
    for (auto &v : s.r.clean) v.clear();
    for (auto &v : s.r.coh) v.clear();
    s.over = r.overload;
    if (s.kind == K_MOTOR) {
        s.axis_used = std::clamp(r.worst, 0, 2);
        s.value = r.v_rms;
    } else {
        int w = 0;
        for (int a = 1; a < 3; ++a)
            if (r.axis[a].v_rms_mms > r.axis[w].v_rms_mms) w = a;
        s.axis_used = w;
        s.value = r.axis[w].v_rms_mms;
    }
    s.n = r.averages;
    s.seconds = int(float(now - s_t0) / 1e6f + 0.5f);
    finish(DONE, H_NONE, now);
}
}  // namespace

State state() {
    std::lock_guard<std::mutex> l(s_mu);
    return s;
}
bool active() {
    std::lock_guard<std::mutex> l(s_mu);
    return s.step == COUNT || s.step == RUN;
}
bool shown() {
    std::lock_guard<std::mutex> l(s_mu);
    return s.shown;
}

bool start(Sensor sensor, Kind k, int count_s, int seconds, int64_t now) {
    std::lock_guard<std::mutex> l(s_mu);
    if (sensor >= SENSORS || s.step == COUNT || s.step == RUN) return false;
    if (count_s == 0) count_s = sensor == VIB ? VIB_COUNT_S : COUNT_S;
    if (seconds == 0) seconds = WINDOW_S;
    if (count_s < MIN_COUNT_S || count_s > MAX_COUNT_S || seconds < MIN_WINDOW_S || seconds > MAX_WINDOW_S) return false;
    ++s.seq;
    s_lost = 0, s_start = now, s_moves = 0, s_sat = false, s_have_ref = false;
    s.turn_max = 0, s.moves = 0;
    s.sensor = sensor, s.kind = k, s.count_s = count_s, s.seconds = seconds, s.shown = true;
    count(now, H_NONE);
    return true;
}

void cancel() {
    std::lock_guard<std::mutex> l(s_mu);
    if (s.step == COUNT || s.step == RUN) s.step = CANCELLED, s.hint = H_NONE;
    s.shown = false;
}

void dismiss() {
    cancel();
}

bool tick(const Input &in) {
    std::lock_guard<std::mutex> l(s_mu);
    const int64_t now = in.now_us;
    if (s.step != COUNT && s.step != RUN) {
        const bool kept = s.step == DONE || s.step == FAILED;   // a result or "no data" waits on the screen for a button
        if (s.shown && (!kept || now - s_done_us > SHOWN_US)) s.shown = false;
        return false;
    }
    if (!in.sensor_ok) {   // a sensor that is still starting is not "silent" yet
        if (!s_lost) s_lost = now;
        count(now, now - s_lost > 3000000 ? H_NO_SENSOR : H_NONE);
        return false;
    }
    s_lost = 0;
    if (s.sensor == MAG && s.step == RUN && in.flag_b) s_sat = true;
    // A stick that was moved (the gravity vector turned) starts the countdown again; no vector, no check.
    // Sound does not care how the stick lies or whether it is in a hand: only the microphone must stay open.
    if (in.grav_ok && s.sensor != SND && now - s_start >= SETTLE_US) {
        float m = std::sqrt(in.grav[0] * in.grav[0] + in.grav[1] * in.grav[1] + in.grav[2] * in.grav[2]);
        if (m > 0.6f && m < 1.4f) {
            bool moved = false;
            if (s_have_ref) {
                float rm = std::sqrt(s_ref[0] * s_ref[0] + s_ref[1] * s_ref[1] + s_ref[2] * s_ref[2]);
                const float c = (in.grav[0] * s_ref[0] + in.grav[1] * s_ref[1] + in.grav[2] * s_ref[2]) / (m * rm);
                moved = c < MOVED_COS;
                s.turn_max = std::max(s.turn_max, float(std::acos(std::clamp(c, -1.0f, 1.0f)) * 57.29578f));
            }
            if (moved || !s_have_ref) {
                for (int a = 0; a < 3; ++a) s_ref[a] = in.grav[a];
                s_have_ref = true;
            }
            if (moved) {
                ++s_moves, s.moves = s_moves;
                count(now, H_MOVED);
                return false;
            }
        }
    }
    // Never calm (the stick in a hand, a table that is hit again and again): an answer, not an endless wait.
    // Only a moved stick counts: the vibration of a running machine does not turn the gravity vector.
    if (now - s_start > int64_t(s.count_s + MAX_WAIT_S) * 1000000) {
        finish(FAILED, s_moves > 0 ? H_UNSTEADY : H_NO_DATA, now);
        return false;
    }
    const float t = float(now - s_t0) * 1e-6f;
    if (s.step == COUNT) {
        s.left = std::clamp(s.count_s - int(t), 0, s.count_s);
        if (t > 4) s.hint = H_NONE;
        if (t < s.count_s) return false;
        if (s.sensor == VIB) {
            // Right after a restart of the analysis the old result is still the latest: nothing to compare yet.
            if (!in.r || !in.r->seq) return false;
        }
        s.step = RUN;
        s.hint = H_NONE;
        s_t0 = now;
        s_last = 0;
        s.progress = 0;
        clear_acc();
        if (s.sensor == VIB) {
            s_seq0 = in.r->seq;
            return true;   // every measurement is averaged from scratch
        }
        return false;
    }
    // RUN
    if (s.sensor == VIB) {
        if (!in.r) return false;
        const int need = std::clamp(in.need, 1, 32);
        const bool own = in.r->seq != s_seq0 && t > 1.0f;   // a result of this measurement
        const float part = own ? float(std::min(in.r->averages, need)) / need : 0.f;
        s.progress = std::min(0.99f, std::min(part, t / 5.0f));
        if (own && t >= 5.0f && (in.r->averages >= need || t > 60)) close_vib(*in.r, now);
        else if (t > 90) finish(FAILED, H_NO_DATA, now);
        return false;
    }
    const float total = float(SKIP_S + s.seconds);
    s.progress = std::min(0.99f, t / total);
    if (t >= SKIP_S && in.valid && now - s_last >= SAMPLE_US) {
        s_last = now;
        accept(in);
    }
    if (t >= total) close_scalar(now);
    return false;
}
}  // namespace meas
