// The microphone gain decision of the sound level meter (main/gain_logic.h): steps down on overload, never moves while fixed.
#include "gain_logic.h"
#include "test.h"

TEST("Gain: overload steps down 6 dB at a time to zero, then stays") {
    gain::Ctl c{8, 8, 0};
    int w = gain::next(c, true, -0.1f, false, -1); CHECK(w == 6); c.pga = w;
    w = gain::next(c, true, -0.1f, false, -1); CHECK(w == 4); c.pga = w;
    c.pga = 1; w = gain::next(c, true, -0.1f, false, -1); CHECK(w == 0); c.pga = w;
    w = gain::next(c, true, -0.1f, false, -1); CHECK(w == 0);
}
TEST("Gain: a quiet room steps up one step after 2 s, never above the calibrated setting") {
    gain::Ctl c{4, 5, 0};
    int w = c.pga;
    for (int i = 0; i < gain::QUIET_BLOCKS - 1; ++i) { w = gain::next(c, false, -50.f, false, -1); CHECK(w == 4); }
    w = gain::next(c, false, -50.f, false, -1); CHECK(w == 5); c.pga = w;
    for (int i = 0; i < 100; ++i) CHECK(gain::next(c, false, -50.f, false, -1) == 5);
}
TEST("Gain: a measurement (fixed) keeps the gain whatever the signal does") {
    gain::Ctl c{6, 8, 0};
    for (int i = 0; i < 200; ++i) {
        CHECK(gain::next(c, true, 0.f, true, -1) == 6);      // clipping
        CHECK(gain::next(c, false, -60.f, true, -1) == 6);   // silence
        CHECK(gain::next(c, false, -60.f, true, 2) == 6);    // even a slider
    }
}
TEST("Gain: the slider is taken, limited to the calibrated setting") {
    gain::Ctl c{8, 8, 0};
    CHECK(gain::next(c, false, -10.f, false, 3) == 3);
    CHECK(gain::next(c, false, -10.f, false, 10) == 8);
    gain::Ctl z{0, 0, 0};
    CHECK(gain::next(z, true, 0.f, false, -1) == 0);   // the stick, if it is already at the minimum: nothing to lower
}
