// The tachometer's signal check (main/tacho_sig.h) on synthetic edge streams: nothing turning -> no number; a turning mark -> the number.
#include <cmath>
#include <cstdint>
#include <vector>

#include "tacho_sig.h"
#include "test.h"

namespace {
uint32_t s_seed = 12345;
double rnd() {   // 0..1, the same every run
    s_seed = s_seed * 1664525u + 1013904223u;
    return (s_seed >> 8) / double(1 << 24);
}

struct Run {
    tacho::Edges e;
    std::vector<uint32_t> per;
    int shown = 0;          // how many times a number would have been shown (after each new period)
    float last_rpm = 0;
    int periods = 0;
    void edge(int64_t t) {
        uint32_t p = tacho::edge_period(e, t);
        if (!p) return;
        per.push_back(p);
        ++periods;
        float r = 0;
        if (tacho::steady(per.data(), int(per.size()), &r)) ++shown, last_rpm = r;
    }
};

// A turning mark: a pass of `looks` answers (the burst train looks every 1.3 ms) once per period; wobble = +-fraction of the period.
Run turning(double rpm, int revs, double wobble, int looks = 3) {
    Run r;
    const double T = 60e6 / rpm;
    double t = 1e6;
    for (int i = 0; i < revs; ++i) {
        for (int k = 0; k < looks; ++k) r.edge(int64_t(t + k * 1316));
        t += T * (1.0 + wobble * (rnd() * 2 - 1));
    }
    return r;
}
// Lone answers at random (exponential gaps, mean 1/rate seconds): light, lamps, a table that now and then reflects.
Run noise(double rate, double seconds) {
    Run r;
    double t = 1e6;
    const double end = t + seconds * 1e6;
    while (t < end) {
        t += -std::log(1 - rnd()) / rate * 1e6;
        r.edge(int64_t(t));
    }
    return r;
}
}  // namespace

TEST("Tacho: nothing turning gives no number: silence, random light, a flickering lamp, a flooded receiver") {
    for (double rate : {0.2, 0.5, 1.0, 3.0, 10.0, 30.0, 100.0, 300.0}) {   // lone answers a second, from a dim room to a bright window
        Run r = noise(rate, 3000);
        CHECK(r.shown * 20000 <= r.periods);   // an hour of it: at most one chance window in 20000 periods (measured: 1 in 100000 at worst)
    }
    for (double hz : {100.0, 120.0}) {         // a lamp on the mains: a flicker every 8..10 ms is no shaft (faster than 4000 rpm)
        Run r;
        for (int i = 0; i < 20000; ++i) r.edge(1000000 + int64_t(i * 1e6 / hz));
        CHECK(r.shown == 0);
    }
    Run flood;                                  // the receiver answers every look: one long pass, no gaps, no periods
    for (int i = 0; i < 20000; ++i) flood.edge(1000000 + int64_t(i) * 1316);
    CHECK(flood.periods == 0 && flood.shown == 0);
    Run none;                                   // silence
    CHECK(none.periods == 0 && none.shown == 0);
}
TEST("Tacho: a table that reflects: the answers break off now and then, in bursts") {
    Run r;   // passes of random length at random intervals (a reflecting surface under a hand-held stick)
    double t = 1e6;
    for (int i = 0; i < 5000; ++i) {
        int looks = 1 + int(rnd() * 12);
        for (int k = 0; k < looks; ++k) r.edge(int64_t(t + k * 1316));
        t += 8000 + rnd() * 2.5e6;
    }
    CHECK(r.shown == 0);
}
TEST("Tacho: a turning mark gives its speed: 60 to 3000 rpm, slow ones, uneven ones") {
    for (double rpm : {60.0, 120.0, 600.0, 1450.0, 3000.0}) {
        Run r = turning(rpm, 70, 0.0);
        CHECK(r.shown > 55 && std::fabs(r.last_rpm - rpm) < rpm * 0.01);
    }
    for (double rpm : {1.0, 2.0, 5.0, 10.0, 30.0}) {   // slow: the first number after 9 passes
        Run r = turning(rpm, 14, 0.0, 6);
        CHECK(r.shown >= 4 && std::fabs(r.last_rpm - rpm) < rpm * 0.01);
    }
    for (double rpm : {10.0, 300.0, 1500.0}) {          // uneven turning of +-15 % in the period
        Run r = turning(rpm, 60, 0.15);
        CHECK(r.shown > 40 && std::fabs(r.last_rpm - rpm) < rpm * 0.2);
    }
    Run r = turning(1500, 40, 0.0, 1);                    // one look per pass is enough
    CHECK(r.shown > 20);
}
TEST("Tacho: the number goes after the mark is gone and a first number needs eleven passes (nine when slow)") {
    Run r = turning(600, 10, 0.0);                        // ten passes: nine periods: not yet (a fast one needs ten periods)
    CHECK(r.shown == 0);
    r = turning(600, 11, 0.0);
    CHECK(r.shown == 1);
    r = turning(60, 9, 0.0);                              // slow: eight periods
    CHECK(r.shown == 1);
    Run s = turning(600, 30, 0.0);
    s.edge(s.e.last_start + 400000);                      // a lone answer after the mark stopped: a period of 0.4 s breaks the run
    CHECK(s.shown >= 20);
    uint32_t before = uint32_t(s.shown);
    s.edge(s.e.last_start + 400000);
    s.edge(s.e.last_start + 700000);
    CHECK(uint32_t(s.shown) == before);
}
