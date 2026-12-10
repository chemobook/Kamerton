#pragma once
// Is the signal of the sensor believable? Plain C++ (no ESP-IDF), tested in tests/test_sigcheck.cpp.
#include <cmath>
#include <cstdint>

namespace sigcheck {

// Highest reading that is surely not cut off: 2 % below the full scale (g).
inline float clip_level(float range_g, float lsb_mg) {
    float digits = 32767 * lsb_mg * 1e-3f;      // what 16 bits can hold; the LIS3DSH at 4 g stops at 3.93
    return 0.98f * (digits > 0 && digits < range_g ? digits : range_g);
}

// The sensor hit its range in this block (interleaved x, y, z): the numbers computed from it are too low.
inline bool overloaded(const float *xyz, int frames, float level) {
    if (level <= 0) return false;
    int hits = 0;
    for (int i = 0; i < frames * 3; ++i)
        if (std::fabs(xyz[i]) >= level && ++hits >= 3) return true;
    return false;
}

// An axis that never changes: a real sensor always has some noise in the last digits.
inline bool constant(const float *xyz, int frames) {
    if (frames < 2) return false;
    for (int a = 0; a < 3; ++a) {
        int i = 1;
        while (i < frames && xyz[i * 3 + a] == xyz[a]) ++i;
        if (i == frames) return true;
    }
    return false;
}

// The same over the stream, read by read.
class Watch {
public:
    void start(int64_t now_us) {
        have_ = false;
        for (int a = 0; a < 3; ++a) seen_[a] = false, t_[a] = now_us;
    }
    void feed(const float *xyz, int frames, int64_t now_us) {
        for (int i = 0; i < frames; ++i)
            for (int a = 0; a < 3; ++a) {
                float x = xyz[i * 3 + a];
                if (have_ || i) {
                    if (x != v_[a]) seen_[a] = true, t_[a] = now_us;
                }
                v_[a] = x;
            }
        if (frames > 0) have_ = true;
    }
    bool alive() const { return seen_[0] && seen_[1] && seen_[2]; }         // every axis has moved since start()
    bool stuck(int64_t now_us) const {                                      // an axis stands still for 2 s (no new data counts too)
        for (int64_t t : t_) if (now_us - t > 2000000) return true;
        return false;
    }

private:
    bool have_ = false, seen_[3] = {};
    float v_[3] = {};
    int64_t t_[3] = {};
};

}  // namespace sigcheck
