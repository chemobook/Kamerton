#pragma once
// The tachometer's signal check (pure code, no hardware: tests/test_tacho.cpp runs it on synthetic edge streams).
// A pass of the mark = a group of receiver answers; the time from the start of one group to the start of the next is a period.
// Any ambient light, a reflecting table or a lamp makes lone answers too, and every one of them would close a "period" and show
// a number. A speed is shown only while the last SIG_N periods agree: that is what a turning mark does and noise does not.
#include <algorithm>
#include <cstdint>

namespace tacho {
constexpr int SIG_FAST = 10;                      // periods in a row that must agree (11 passes of the mark) ...
constexpr int SIG_SLOW = 8;                       // ... 8 where the period is over half a second (a lone answer that long is rarer)
constexpr uint32_t SLOW_US = 500000;
constexpr int SIG_N = SIG_FAST;                   // how many periods the caller keeps
constexpr float SIG_TOL = 0.20f;                  // each within +-20 % of their median (uneven turning of +-15 % passes)
constexpr uint32_t MIN_PERIOD_US = 15000;         // 4000 rpm: faster is not a shaft (and mains lamps flicker at 8..10 ms)
constexpr uint32_t MAX_PERIOD_US = 65000000;      // 0.92 rpm (a turn every minute still counts)
constexpr int64_t GAP_US = 4 * (526 + 790);       // no answer this long = the mark has left (4 looks of the burst train)

// Edge stream -> periods. Call with the time of every falling edge of the receiver; returns the period (us) when this edge
// starts a new pass and there was a pass before it, else 0.
struct Edges {
    volatile int64_t last_edge = 0, last_start = 0;
    volatile uint32_t echoes = 0;
};
static inline __attribute__((always_inline)) uint32_t edge_period(Edges &e, int64_t t) {
    uint32_t p = 0;
    e.echoes = e.echoes + 1;
    if (t - e.last_edge > GAP_US) {                       // first answer of a new pass of the mark
        if (e.last_start && t - e.last_start < int64_t(MAX_PERIOD_US)) p = uint32_t(t - e.last_start);
        e.last_start = t;
    }
    e.last_edge = t;
    return p;
}

namespace detail {
inline bool agree(const uint32_t *per, int n, int N, bool slow, float *rpm, uint32_t *median_us) {
    if (n < N) return false;
    uint32_t v[SIG_FAST], s[SIG_FAST];
    for (int i = 0; i < N; ++i) v[i] = s[i] = per[n - N + i];
    std::sort(s, s + N);
    const uint32_t med = (s[N / 2 - 1] + s[N / 2]) / 2;
    if (med < MIN_PERIOD_US || med > MAX_PERIOD_US || (slow && med < SLOW_US)) return false;
    for (int i = 0; i < N; ++i)
        if (float(v[i]) < float(med) * (1.f - SIG_TOL) || float(v[i]) > float(med) * (1.f + SIG_TOL)) return false;
    if (rpm) *rpm = 60e6f / float(med);
    if (median_us) *median_us = med;
    return true;
}
}  // namespace detail

// per = the newest periods, oldest first. true: they agree; rpm = the median, median_us = the median period.
inline bool steady(const uint32_t *per, int n, float *rpm = nullptr, uint32_t *median_us = nullptr) {
    return detail::agree(per, n, SIG_SLOW, true, rpm, median_us) || detail::agree(per, n, SIG_FAST, false, rpm, median_us);
}
}  // namespace tacho
