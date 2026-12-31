#pragma once
// The colour scale and the bar scale of the stick's sound graphs, apart from the screen so that it can be tested on a computer.
// A fixed 20..80 dB scale painted a loud room (a vacuum cleaner, an engine room at 100 dB) red from edge to edge. Now the
// colours follow the level of the whole picture: the bottom is the quiet part (10th percentile), the top is just over the
// loudest band, so what stands out of the general noise is warm and the general noise is cool. The numbers (dB) never change,
// the page shows the real limits. A quiet room stays cool: the top of the colours is never below FLOOR_HI.
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace snd_scale {
constexpr float LO_MIN = 20.f;     // the bottom of the colours is never below this
constexpr float FLOOR_HI = 70.f;   // the top of the colours is never below this: a quiet room does not turn red
constexpr float MIN_SPAN = 25.f;   // the colours cover at least this many dB
constexpr float BAR_SPAN = 60.f;   // the bars show a window of this height; it was 20..80 dB
constexpr float BAR_TOP_MIN = 80.f;
struct Range { float lo, hi; };

// Levels in whole dB (0..127), counted; 0 or less (no data) is left out.
struct Hist {
    uint32_t n = 0, h[128] = {};
    void add(float db) { if (db > 0.f) { ++h[std::min(127, int(db + .5f))]; ++n; } }
    float pct(float p) const {   // the level under which p (0..1) of the values lie
        if (!n) return 0.f;
        uint32_t need = uint32_t(std::ceil(p * n)), a = 0;
        for (int i = 0; i < 128; ++i) { a += h[i]; if (a >= need) return float(i); }
        return 127.f;
    }
};

inline Range range(const Hist &h) {
    if (!h.n) return {LO_MIN, FLOOR_HI};
    float lo = std::max(LO_MIN, h.pct(.10f));
    float hi = std::max({h.pct(.99f) + 3.f, lo + MIN_SPAN, FLOOR_HI});
    return {lo, hi};
}
// The shown range follows the new one slowly (k of the way each redraw); the first time (prev.hi <= 0) it takes it at once.
inline Range follow(Range prev, Range now, float k = .25f) {
    if (prev.hi <= 0.f) return now;
    return {prev.lo + (now.lo - prev.lo) * k, prev.hi + (now.hi - prev.hi) * k};
}
inline float pos(float db, Range r) { return std::clamp((db - r.lo) / (r.hi - r.lo), 0.f, 1.f); }   // 0..1 along the colours

// The bars: the top of the window is the loudest peak rounded up to 10 dB, never below 80; it is 60 dB high.
inline float bar_top(float max_db) { return std::max(BAR_TOP_MIN, std::ceil((max_db + 3.f) / 10.f) * 10.f); }
inline float bar_bottom(float top) { return top - BAR_SPAN; }
}  // namespace snd_scale
