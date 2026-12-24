#pragma once
// Magnetometer maths, with no hardware in it (so it is tested on a computer, tests/test_mag.cpp).
// Input: samples X, Y, Z in gauss at about 200-260 Hz. Output, ten times a second:
//   field   the size of the vector minus the zero point, RMS over 0.5 s (so a DC and an AC field read alike),
//   x y z   the mean over that window minus the zero point,
//   ac      RMS of the varying part, type AC when it is >= MAG_AC_SHARE of the field and a mains frequency is found,
//   hz      50 or 60 Hz +-2 found with Goertzel's filter over the last second (0 = none),
// plus the verdict for a solenoid: field present / weak (against a reference) / none.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "config.h"

namespace magcalc {

constexpr int RING = 256;            // samples kept (about 1.3 s)
constexpr int FIELD_WIN = 100;       // 0.5 s: field, mean, RMS of the varying part
constexpr int FREQ_WIN = 200;        // 1 s: the mains frequency (1 Hz resolution)

struct Result {
    bool zeroing = false;            // the zero point is being taken (first second after the entry or the button)
    bool valid = false;              // enough samples for a field
    float field = 0;                 // gauss
    float x = 0, y = 0, z = 0;       // gauss, zero point removed
    float ac = 0;                    // gauss RMS of the varying part
    float hz = 0;                    // 0 = no mains frequency
    bool ac_type = false;            // "Переменное"
    float rate = 0;                  // samples per second as measured
};

class Analyzer {
public:
    void reset() {   // no temporary object: the buffers are 5 KB, too much for a task's stack
        head_ = 0;
        z_[0] = z_[1] = z_[2] = 0;
        r_ = Result();
        zero();
    }
    // Takes the zero point again from the next second of samples.
    void zero() { zeroing_ = true; zn_ = 0; zs_[0] = zs_[1] = zs_[2] = 0; zt0_ = -1; }
    bool zeroing() const { return zeroing_; }
    const float *zero_point() const { return z_; }

    // One new sample (gauss) and its time in microseconds. Every PUSH_EVERY-th sample refreshes the result.
    void push(const float v[3], int64_t t_us) {
        int i = head_ % RING;
        for (int a = 0; a < 3; ++a) s_[a][i] = v[a];
        t_[i] = t_us;
        ++head_;
        if (zeroing_) {
            if (zt0_ < 0) zt0_ = t_us;
            for (int a = 0; a < 3; ++a) zs_[a] += v[a];
            ++zn_;
            if (t_us - zt0_ >= int64_t(cfg::MAG_ZERO_S * 1e6f) && zn_ >= 20) {
                for (int a = 0; a < 3; ++a) z_[a] = zs_[a] / float(zn_);
                zeroing_ = false;
            }
        }
        if (head_ % 20 == 0) update();
        r_.zeroing = zeroing_;
    }
    const Result &result() const { return r_; }
    // The last N samples of the field (vector size minus the zero point), newest last; for the web graph.
    float last_field() const { return r_.field; }

private:
    float s_[3][RING] = {};
    int64_t t_[RING] = {};
    int head_ = 0;
    bool zeroing_ = false;
    int zn_ = 0;
    int64_t zt0_ = -1;
    double zs_[3] = {};
    float z_[3] = {};
    Result r_;

    float at(int a, int back) const { return s_[a][(head_ - 1 - back + RING * 2) % RING]; }

    void update() {
        int n = std::min(head_, FIELD_WIN);
        if (n < FIELD_WIN / 2) return;
        // Samples per second from the time stamps over the last second or so.
        int span = std::min(head_, RING) - 1;
        if (span >= 20) {
            int64_t t1 = t_[(head_ - 1) % RING], t0 = t_[(head_ - 1 - span + RING * 2) % RING];
            if (t1 > t0) r_.rate = float(span) * 1e6f / float(t1 - t0);
        }
        double m[3] = {0, 0, 0}, vr[3] = {0, 0, 0};
        for (int a = 0; a < 3; ++a) {
            for (int k = 0; k < n; ++k) m[a] += at(a, k);
            m[a] /= n;
            for (int k = 0; k < n; ++k) {
                double d = at(a, k) - m[a];
                vr[a] += d * d;
            }
            vr[a] /= n;
        }
        double dx = m[0] - z_[0], dy = m[1] - z_[1], dz = m[2] - z_[2];
        double dc2 = dx * dx + dy * dy + dz * dz;
        double ac2 = vr[0] + vr[1] + vr[2];
        r_.valid = !zeroing_;
        r_.x = float(dx), r_.y = float(dy), r_.z = float(dz);
        r_.ac = float(std::sqrt(ac2));
        r_.field = zeroing_ ? 0.0f : float(std::sqrt(dc2 + ac2));
        // Mains frequency on the axis that moves most.
        r_.hz = 0;
        int best = vr[1] > vr[0] ? 1 : 0;
        if (vr[2] > vr[best]) best = 2;
        if (head_ >= FREQ_WIN && r_.rate > 100 && vr[best] > 1e-8) r_.hz = mains(best, m[best], vr[best]);
        r_.ac_type = r_.field > 0 && r_.hz > 0 && r_.ac >= cfg::MAG_AC_SHARE * r_.field;
    }

    // The strongest of 47..53 and 57..63 Hz (0.5 Hz steps) in the last second, when it carries most of the axis' varying part.
    float mains(int a, double mean, double var) const {
        const int N = FREQ_WIN;
        double fs = r_.rate;
        double bestp = 0, bestf = 0;
        for (int half = 0; half < 2; ++half) {
            double base = half ? 57.0 : 47.0;
            for (int k = 0; k <= 12; ++k) {
                double f = base + 0.5 * k;
                double w = 2.0 * M_PI * f / fs, c = 2.0 * std::cos(w), s1 = 0, s2 = 0;
                for (int i = N - 1; i >= 0; --i) {   // oldest first
                    double x = at(a, i) - mean;
                    double s0 = x + c * s1 - s2;
                    s2 = s1, s1 = s0;
                }
                double p = s1 * s1 + s2 * s2 - c * s1 * s2;
                if (p > bestp) bestp = p, bestf = f;
            }
        }
        double amp2 = 4.0 * bestp / (double(N) * N);                // amplitude^2 of the tone
        double tone_ms = amp2 / 2.0;                                // its mean square
        if (tone_ms < cfg::MAG_TONE_SHARE * var) return 0;
        if (std::fabs(bestf - 50.0) <= 2.0 || std::fabs(bestf - 60.0) <= 2.0) return float(bestf);
        return 0;
    }
};

// ---- the solenoid verdict ----
enum Verdict { V_NONE, V_WEAK, V_OK };
struct Judgement {
    Verdict v = V_NONE;
    int weaker_pct = 0;     // V_WEAK: how much below the reference
};
// ref <= 0: no reference stored.
inline Judgement judge(float field, float ref) {
    Judgement j;
    if (field < cfg::MAG_NO_FIELD_GS) { j.v = V_NONE; return j; }
    if (ref > 0 && field < ref * (1.0f - cfg::MAG_WEAK_FRAC)) {
        j.v = V_WEAK;
        j.weaker_pct = int(std::lround((1.0f - field / ref) * 100.0f));
        return j;
    }
    j.v = V_OK;
    return j;
}

}  // namespace magcalc
