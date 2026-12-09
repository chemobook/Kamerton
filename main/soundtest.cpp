#include "soundtest.h"

#include <esp_log.h>
#include <esp_timer.h>

#include <cmath>
#include <mutex>

#include "settings.h"

namespace soundtest {
namespace {
constexpr float SPACING_S = 16;      // tone start to tone start in the file
constexpr float HOLD_START_S = 3;    // 50 Hz held this long arms the test
constexpr float ARM_TIMEOUT_S = 40;  // 80 Hz must follow within this time
constexpr int MIN_HITS = 2;          // results on a tone to count it caught
constexpr float SHOW_S = 120;        // the result stays this long without a press

std::mutex s_mu;
State s_st;
bool s_armed = false;     // 50 Hz seen, waiting for 80 Hz before showing anything
int64_t s_50_since = 0;   // first result of the current 50 Hz run
int64_t s_t0 = 0;         // test start (first 50 Hz result)
int64_t s_done_at = 0;
float s_sum[STEPS] = {};

void reset_locked() {
    s_st = State();
    for (int i = 0; i < STEPS; ++i) s_st.steps[i].set = TONES[i], s_sum[i] = 0;
    s_armed = false;
    s_t0 = 0;
}

void finish_locked(int64_t now) {
    bool en = settings::en();
    s_st.phase = DONE;
    s_done_at = now;
    s_st.caught = 0;
    for (auto &s : s_st.steps) s_st.caught += s.hits >= MIN_HITS;
    s_st.passed = s_st.caught == STEPS;
    bool low = s_st.steps[1].hits < MIN_HITS || s_st.steps[2].hits < MIN_HITS;
    bool high = s_st.steps[4].hits < MIN_HITS || s_st.steps[5].hits < MIN_HITS;
    s_st.reason = s_st.passed ? ""
                : low && high ? (en ? "Too little vibration: louder, or press the device to the speaker"
                                    : "Мало вибрации: сделайте громче или прижмите прибор к колонке")
                : low ? (en ? "The speaker plays low notes weakly" : "Колонка слабо играет низкие частоты")
                : high ? (en ? "High notes did not reach the sensor: lay the device flat on the cabinet"
                             : "Высокие частоты не дошли до датчика: положите прибор плотно на корпус")
                       : (en ? "A tone was missed: play the file again" : "Тон пропущен: включите файл ещё раз");
    ESP_LOGI("soundtest", "done: %d of %d", s_st.caught, STEPS);
}
}  // namespace

void feed(const analysis::Result &r) {
    if (!r.seq || analysis::frozen()) return;
    int64_t now = r.time_us ? r.time_us : esp_timer_get_time();
    // the strongest line over the three axes, if it stands out of that axis' total
    float f = 0, lv = 0;
    for (const auto &a : r.axis)
        if (a.peak_v_mms > lv && a.peak_v_mms > 0.05f && a.peak_v_mms > 0.5f * a.v_rms_mms) f = a.peak_hz, lv = a.peak_v_mms;
    float tol = std::max(1.5f * r.df, 0.6f);
    auto near = [&](float t) { return f > 0 && std::fabs(f - t) <= tol; };

    std::lock_guard<std::mutex> l(s_mu);
    if (s_st.phase == DONE) {
        if ((now - s_done_at) / 1e6f > SHOW_S) reset_locked();
        return;
    }
    if (s_st.phase == IDLE && !s_armed) {
        if (!near(TONES[0])) { s_50_since = 0; return; }
        if (!s_50_since) s_50_since = now;
        if ((now - s_50_since) / 1e6f < HOLD_START_S) return;
        reset_locked();
        s_armed = true;
        s_t0 = s_50_since;
    }
    float t = (now - s_t0) / 1e6f;
    for (int i = 0; i < STEPS; ++i) {
        float w0 = SPACING_S * i - 4, w1 = SPACING_S * i + 20;
        if (t >= w0 && t <= w1 && near(TONES[i])) {
            s_sum[i] += f;
            s_st.steps[i].got = s_sum[i] / ++s_st.steps[i].hits;
        }
    }
    if (s_armed) {
        if (s_st.steps[1].hits >= MIN_HITS) {
            s_armed = false;
            s_st.phase = RUNNING;
            ESP_LOGI("soundtest", "test sound recognised");
        } else if (t > ARM_TIMEOUT_S) {
            reset_locked();
            s_50_since = 0;
        }
        return;
    }
    s_st.current = std::min(STEPS - 1, std::max(0, int(t / SPACING_S)));
    bool last_done = s_st.steps[STEPS - 1].hits >= 4 && t > SPACING_S * (STEPS - 1) + 10;
    if (last_done || t > SPACING_S * (STEPS - 1) + 22) finish_locked(now);
}

State state() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_st;
}

bool showing() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_st.phase != IDLE;
}

void dismiss() {
    std::lock_guard<std::mutex> l(s_mu);
    reset_locked();
    s_50_since = 0;
}
}  // namespace soundtest
