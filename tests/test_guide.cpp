// The step-by-step measurement (main/guide.cpp): steps, the countdown, a moved device, the verdicts.
#include "test.h"
#include "guide.h"
using namespace guide;

static int64_t s_now;
static analysis::Result lying() {      // on a horizontal pump: Z up, X along the shaft
    analysis::Result r;
    r.seq = 1, r.averages = 4;
    r.grav[2] = 1;
    r.axis[0].v_rms_mms = 9, r.axis[1].v_rms_mms = 2, r.axis[2].v_rms_mms = 3.5f;
    r.iso_ab = 3.2f, r.iso_bc = 5.1f, r.iso_cd = 8.5f;
    return r;
}
static bool run(float secs, analysis::Result &r) {      // true if it asked for a new measurement
    bool asked = false;
    for (float t = 0; t < secs; t += 0.25f) {
        s_now += 250000;
        asked |= tick(s_now, r, true, 4, orient::SHAFT_AUTO);
    }
    return asked;
}
static void to_pump_point() {
    cancel(), reset();
    s_now = 1000000;
    CHECK(choose(O_PUMP, s_now) && choose(O_HORIZ, s_now) && state().step == POINT);
}

TEST("Guide: short presses go through the choices, past the last one they leave") {
    cancel(), reset();
    while (state().sel) click(0);
    CHECK(state().step == CHOOSE && click(0) && state().sel == 1 && click(0) && state().sel == 2 && !click(0) && state().sel == 0);
    hold(0);
    CHECK(state().step == POSE && state().kind == PUMP);
    CHECK(!choose(O_GO, 0));             // not offered here
    click(0), hold(0);
    CHECK(state().step == POINT && state().vertical);
}
TEST("Guide: a pump point: 10 s, a measurement, zone by the radial directions") {
    to_pump_point();
    analysis::Result r = lying();
    hold(s_now);
    CHECK(state().step == COUNT);
    CHECK(!run(9, r) && state().step == COUNT && state().left <= 2);
    CHECK(run(2, r) && state().step == MEASURE);
    run(8, r);
    CHECK(state().step == MEASURE);      // no new result yet: it does not take the old one
    r.seq = 2, r.averages = 2;
    run(3, r);
    CHECK(state().step == MEASURE);
    r.averages = 4;
    run(1, r);
    State s = state();
    CHECK(s.step == RESULT && s.pts[0].done && s.pts[0].zone == analysis::ZONE_B);
    NEAR(s.pts[0].v, 3.5, 0.001);        // the 9 mm/s along the shaft are not judged
    NEAR(s.pts[0].dir[0], 3.5, 0.001); NEAR(s.pts[0].dir[1], 2, 0.001); NEAR(s.pts[0].dir[2], 9, 0.001);
    uint32_t w = s.walk;
    hold(s_now);
    CHECK(state().step == POINT && state().point == 1);
    CHECK(choose(O_FINISH, s_now) && state().step == SUMMARY && state().walk == w + 1 && worst(state()) == 0);
}
TEST("Guide: moved or wrongly turned: the countdown starts again with a hint") {
    to_pump_point();
    analysis::Result r = lying();
    hold(s_now);
    run(8, r);
    r.grav[2] = 0.7f, r.grav[1] = 0.7f;
    run(0.3f, r);
    CHECK(state().hint == H_MOVED && state().left == 10);
    run(6, r);
    CHECK(state().hint == H_NONE && state().left < 10);
    r.grav[0] = 1, r.grav[1] = r.grav[2] = 0;      // the long side stands up on a horizontal pump
    run(20, r);
    CHECK(state().step == COUNT && state().hint == H_ALONG);
    click(s_now);
    CHECK(state().step == POINT && state().point == 0);
}
TEST("Guide: moved during the measurement: again from the countdown") {
    to_pump_point();
    analysis::Result r = lying();
    hold(s_now);
    run(11, r);
    CHECK(state().step == MEASURE);
    r.grav[2] = 0, r.grav[1] = 1;
    run(0.5f, r);
    CHECK(state().step == COUNT && state().hint == H_MOVED);
}
TEST("Guide: a unit: no steps, any position, the largest axis, no zone") {
    cancel(), reset();
    s_now = 1000000;
    CHECK(choose(O_UNIT, s_now) && state().step == COUNT);
    analysis::Result r = lying();
    r.grav[0] = 1, r.grav[2] = 0;
    run(11, r);
    r.seq = 9;
    run(6, r);
    State s = state();
    CHECK(s.step == RESULT && s.pts[0].zone == 0 && s.pts[0].dir[0] < 0);
    NEAR(s.pts[0].v, 9, 0.001);
    hold(s_now);
    CHECK(state().step == SUMMARY);
}
TEST("Guide: no sensor: it says so and does not measure; nothing measured means no summary") {
    to_pump_point();
    analysis::Result r;
    hold(s_now);
    for (int i = 0; i < 80; ++i) tick(s_now += 250000, r, false, 4, 3);
    CHECK(state().step == COUNT && state().hint == H_NO_SENSOR);
    click(s_now);
    for (int i = 0; i < 4; ++i) CHECK(choose(O_SKIP, s_now));
    CHECK(state().step == CHOOSE);
}
