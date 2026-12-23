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
    CHECK(choose(O_HORIZ, s_now) && state().step == POINT);
}

TEST("Guide: short presses go through the choices, past the last one they leave") {
    cancel(), reset();
    while (state().sel) click(0);
    CHECK(state().step == CHOOSE && click(0) && state().sel == 1 && click(0) && state().sel == 2 && !click(0) && state().sel == 0);
    CHECK(!choose(O_GO, 0));             // not offered here
    click(0), hold(0);
    CHECK(state().kind == PUMP);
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
TEST("Guide: a unit: upright with the USB down, the largest axis, the zone by its power") {
    cancel(), reset();
    s_now = 1000000;
    CHECK(choose(O_UNIT, s_now) && state().step == POINT);
    hold(s_now);
    analysis::Result r = lying();
    run(12, r);
    CHECK(state().step == COUNT && state().hint == H_UPRIGHT);     // lying
    r.grav[0] = 1, r.grav[2] = 0;
    run(12, r);
    CHECK(state().step == COUNT && state().hint == H_UPRIGHT);     // upside down
    r.grav[0] = -1;
    run(12, r);
    CHECK(state().step == MEASURE);
    r.seq = 9;
    run(6, r);
    State s = state();
    CHECK(s.step == RESULT && s.pts[0].zone == 0 && s.pts[0].dir[0] < 0);
    NEAR(s.pts[0].v, 9, 0.001);
    r.iso_name = "10816-1 III", r.iso_ab = 1.8f, r.iso_bc = 4.5f, r.iso_cd = 11.2f;   // the power came afterwards
    run(0.5f, r);
    CHECK(state().pts[0].zone == analysis::ZONE_C);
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
TEST("Guide: a longer countdown, a point out of order, two points are enough") {
    to_pump_point();
    timer(30);
    CHECK(point(2) && state().point == 2 && !point(4));
    analysis::Result r = lying();
    hold(s_now);
    CHECK(!run(25, r) && state().step == COUNT && state().left > 0);
    CHECK(run(8, r));
    timer(10);
    r.seq = 5;
    run(7, r);
    CHECK(state().step == RESULT && state().pts[2].done && point(0));
    hold(s_now);
    run(11, r);
    r.seq = 6;
    run(7, r);
    CHECK(state().step == RESULT && choose(O_FINISH, s_now) && state().step == SUMMARY);
    CHECK(state().pts[0].done && state().pts[2].done && !state().pts[1].done && !point(1));
    CHECK(choose(O_NEW, s_now));
}
TEST("Guide: a pump without a passport is judged by the pump norm, limits set by hand stay") {
    to_pump_point();
    analysis::Result r = lying();
    r.iso_name = "set", r.iso_ab = 1.4f, r.iso_bc = 2.8f, r.iso_cd = 4.5f;
    hold(s_now);
    run(11, r);
    r.seq = 2;
    run(7, r);
    CHECK(state().step == RESULT && state().pts[0].zone == analysis::ZONE_B);   // 3.5 mm/s
    r.iso_cd = 3.0f;
    run(0.5f, r);
    CHECK(state().pts[0].zone == analysis::ZONE_D);
    cancel(), reset();
}
TEST("Guide: an overloaded sensor gives no good verdict, zone D stays, the overloaded point leads the summary") {
    to_pump_point();
    analysis::Result r = lying();
    r.overload = true;
    hold(s_now);
    run(11, r);
    r.seq = 2;
    run(7, r);
    State s = state();
    CHECK(s.step == RESULT && s.pts[0].over && s.pts[0].zone == analysis::ZONE_NONE);   // 3.5 mm/s would be B
    hold(s_now);
    hold(s_now);
    r.overload = false, r.axis[2].v_rms_mms = 6;
    run(11, r);
    r.seq = 3;
    run(7, r);
    CHECK(state().pts[1].zone == analysis::ZONE_C && worst(state()) == 0);
    hold(s_now);
    hold(s_now);
    r.overload = true, r.axis[2].v_rms_mms = 9;
    run(11, r);
    r.seq = 4;
    run(7, r);
    CHECK(state().pts[2].zone == analysis::ZONE_D && worst(state()) == 2);
    cancel(), reset();
}

TEST("Guide: express is one point of the user's choice, with no summary, and no zone without a norm") {
    cancel(), reset(), mode_express(false);
    mode_express(true);
    CHECK(state().express && state().step == CHOOSE);
    Opt o[3];
    CHECK(options(state(), o) == 2 && o[0] == O_HORIZ && o[1] == O_VERT);
    s_now = 1000000;
    CHECK(choose(O_HORIZ, s_now) && state().step == POINT);
    CHECK(choose(O_SKIP, s_now) && state().point == 1 && state().step == POINT);    // the next point to choose from
    for (int i = 0; i < 3; ++i) choose(O_SKIP, s_now);
    CHECK(state().point == 0);                                                      // round and round, no summary
    analysis::Result r = lying();
    r.iso_name = "set", r.iso_ab = 1.4f, r.iso_bc = 2.8f, r.iso_cd = 4.5f;          // the norm was never set
    CHECK(choose(O_GO, s_now));
    for (float t = 0; t < 30 && state().step < RESULT; t += 0.25f) { r.seq++; s_now += 250000; tick(s_now, r, true, 4, orient::SHAFT_AUTO); }
    CHECK(state().step == RESULT && state().pts[0].done && state().pts[0].zone == 0);
    CHECK(options(state(), o) == 2 && o[0] == O_AGAIN && o[1] == O_NEW);
    mode_express(false);
    CHECK(!state().express && state().step == CHOOSE && !state().pts[0].done);
}
TEST("Guide: the magnetometer is averaged over the measurement of a point, and can be switched off for the walk") {
    for (bool skip : {false, true}) {
        mag_skip(skip);
        to_pump_point();
        analysis::Result r = lying();
        CHECK(choose(O_GO, s_now));
        for (float t = 0; t < 30 && state().step < RESULT; t += 0.25f) {
            r.seq++;
            s_now += 250000;
            mag_feed(true, 2.0f, 0.5f, 50);
            tick(s_now, r, true, 4, orient::SHAFT_AUTO);
        }
        CHECK(state().step == RESULT);
        const Point &p = state().pts[0];
        CHECK(p.mag == !skip);
        if (!skip) CHECK(std::fabs(p.mag_b - 2.0f) < 1e-3f && std::fabs(p.mag_ac - 0.5f) < 1e-3f && p.mag_hz == 50);
    }
    mag_skip(false);
}
