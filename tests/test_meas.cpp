// The common measurement of the device card (main/meas.cpp): countdown, a still stick, a window without the first seconds, the figure.
#include "test.h"
#include "meas.h"
using namespace meas;

static int64_t s_now = 1000000;
static Input mk(float x, bool valid = true) {
    Input in;
    in.now_us = s_now, in.sensor_ok = true, in.valid = valid, in.ch[0] = x;
    return in;
}
static void run(float secs, float x, bool valid = true, const float *g = nullptr) {
    for (float t = 0; t < secs; t += 0.2f) {
        s_now += 200000;
        Input in = mk(x, valid);
        if (g) in.grav_ok = true, in.grav[0] = g[0], in.grav[1] = g[1], in.grav[2] = g[2];
        tick(in);
    }
}

TEST("Meas: sound: the countdown, then the window; the first seconds (the touch) are not counted") {
    cancel();
    CHECK(start(SND, K_UNIT, 0, 0, s_now) && state().step == COUNT && state().count_s == 5);
    CHECK(!start(SND, K_UNIT, 0, 0, s_now));             // one at a time
    uint32_t q = state().seq;
    run(4, 90);                                           // the hand is still near: loud
    CHECK(state().step == COUNT && state().left <= 2);
    while (state().step == COUNT) run(0.2f, 90);
    CHECK(state().step == RUN);
    run(SKIP_S - 0.6f, 90);                               // the touch of the button
    run(WINDOW_S + 0.4f, 60);
    State s = state();
    CHECK(s.step == DONE && s.seq == q);
    NEAR(s.value, 60, 0.2);                               // not pulled up by the 90 dB before it
    CHECK(s.n >= 40 && s.n <= 55);
    NEAR(s.sd, 0, 0.3);
    CHECK(shown());
}
TEST("Meas: the sound figure is the equivalent level of the window") {
    cancel();
    start(SND, K_UNIT, 3, 10, s_now);
    run(3.4f, 50);
    run(SKIP_S, 50);
    for (int i = 0; i < 60; ++i) run(0.2f, i % 2 ? 60 : 50);
    State s = state();
    CHECK(s.step == DONE);
    NEAR(s.value, 57.4, 0.4);                             // 10 lg((10^6 + 10^5) / 2), not the plain mean 55
    NEAR(s.vmin, 50, 0.01); NEAR(s.vmax, 60, 0.01);
}
TEST("Meas: speed: the mean and the spread of the revolutions; no mark seen = no figure") {
    cancel();
    start(RPM, K_UNIT, 3, 5, s_now);
    run(3.4f, 1480);
    run(SKIP_S + 5.4f, 1480);
    CHECK(state().step == DONE);
    NEAR(state().value, 1480, 0.01);
    start(RPM, K_UNIT, 3, 5, s_now);
    run(3.4f, 0, false);
    run(SKIP_S + 5.4f, 0, false);
    CHECK(state().step == FAILED && state().hint == H_NO_DATA);
    CHECK(shown());                                       // "no data" waits for a button
}
TEST("Meas: a saturated field sensor says so, not just 'no data'") {
    cancel();
    start(MAG, K_UNIT, 3, 5, s_now);
    for (float t = 0; t < 3.4f + SKIP_S + 5.6f; t += 0.2f) {
        s_now += 200000;
        Input in = mk(0, false);
        in.flag_b = true;
        tick(in);
    }
    CHECK(state().step == FAILED && state().hint == H_SAT);
    start(MAG, K_UNIT, 3, 5, s_now);
    run(3.4f, 0, false);
    run(SKIP_S + 5.4f, 0, false);
    CHECK(state().step == FAILED && state().hint == H_NO_DATA);   // silent, not saturated: still plain no data
}
TEST("Meas: a moved stick starts the countdown again; no vector, no check") {
    cancel();
    start(MAG, K_UNIT, 5, 5, s_now);
    const float up[3] = {0, 0, 1}, tilt[3] = {0, 0.5f, 0.87f};
    run(3, 1, true, up);
    CHECK(state().step == COUNT);
    run(0.4f, 1, true, tilt);
    CHECK(state().step == COUNT && state().hint == H_MOVED && state().left == 5);
    run(5.4f, 1, true, tilt);
    CHECK(state().step == RUN);
    run(0.4f, 1, true, up);                               // moved in the window: from the start
    CHECK(state().step == COUNT && state().n == 0);
}
TEST("Meas: the finger that started it from the button tilts the stick while it leaves: not a move; a real lift later is") {
    cancel();
    start(MAG, K_UNIT, 5, 5, s_now);
    const float up[3] = {0, 0, 1}, press[3] = {0, 0.26f, 0.966f}, lift[3] = {0, 0.42f, 0.907f};   // press ~15 deg (a worse case than a real press), lift ~25 deg
    run(0.8f, 1, true, press);                            // the finger on the button
    run(1.0f, 1, true, up);                               // and off it
    run(2.6f, 1, true, up);
    CHECK(state().hint != H_MOVED && state().moves == 0);
    CHECK(state().step == RUN || state().step == COUNT);
    run(0.4f, 1, true, lift);
    CHECK(state().step == COUNT && state().hint == H_MOVED && state().moves == 1 && state().turn_max > 20.f);
}
TEST("Meas: sound does not care whether the stick moves") {
    cancel();
    start(SND, K_UNIT, 3, 5, s_now);
    const float up[3] = {0, 0, 1}, lift[3] = {0, 0.7f, 0.71f};
    run(3.4f, 55, true, up);
    for (int i = 0; i < 40; ++i) run(0.2f, 55, true, i % 2 ? up : lift);   // in a hand
    CHECK(state().step == DONE && state().hint == H_NONE && state().moves == 0);
}
TEST("Meas: the sensor goes silent: the countdown does not run") {
    cancel();
    start(SND, K_UNIT, 3, 5, s_now);
    for (int i = 0; i < 30; ++i) { s_now += 200000; Input in = mk(60); in.sensor_ok = false; tick(in); }
    CHECK(state().step == COUNT && state().hint == H_NO_SENSOR && state().left == 3);
    cancel();
}
TEST("Meas: bad arguments, cancel, dismiss, the result stays in the state") {
    cancel();
    CHECK(!start(SND, K_UNIT, 1, 10, s_now) && !start(SND, K_UNIT, 5, 1000, s_now) && !start(SENSORS, K_UNIT, 5, 10, s_now));
    start(SND, K_UNIT, 3, 3, s_now);
    cancel();
    CHECK(state().step == CANCELLED && !shown() && !active());
    start(SND, K_UNIT, 3, 3, s_now);
    run(3.4f, 55); run(SKIP_S + 3.4f, 55);
    CHECK(state().step == DONE && shown());
    dismiss();
    CHECK(!shown() && state().step == DONE);              // off the screen, still in the state for the page
    start(SND, K_UNIT, 3, 3, s_now);
    run(3.4f, 55); run(SKIP_S + 3.4f, 55);
    CHECK(shown());
    s_now += SHOWN_US + 1000000;
    tick(mk(55));
    CHECK(!shown() && state().step == DONE);
}
static analysis::Result res(uint32_t seq, int avg) {
    analysis::Result r;
    r.seq = seq, r.averages = avg;
    r.axis[0].v_rms_mms = 2, r.axis[1].v_rms_mms = 6, r.axis[2].v_rms_mms = 3;   // axis 1 is the largest
    r.worst = 2, r.v_rms = 3;                                                     // the worst radial one, by the analysis
    r.iso_ab = 1.8f, r.iso_bc = 4.5f, r.iso_cd = 11.2f;
    r.zone = analysis::ZONE_A;
    return r;
}
TEST("Meas: vibration: the analysis restarts at the window; an old result is not taken; unit and motor figures") {
    for (Kind k : {K_UNIT, K_MOTOR}) {
        cancel();
        start(VIB, k, 0, 0, s_now);
        CHECK(state().count_s == 10);
        analysis::Result r = res(7, 4);
        bool asked = false;
        for (int i = 0; i < 70; ++i) {
            s_now += 200000;
            Input in = mk(0);
            in.r = &r;
            asked |= tick(in);
        }
        CHECK(asked && state().step == RUN);              // the restart was asked once
        for (int i = 0; i < 90; ++i) { s_now += 200000; Input in = mk(0); in.r = &r; tick(in); }
        CHECK(state().step == RUN);                       // the same sequence number: the old result
        r = res(8, 2);
        for (int i = 0; i < 40; ++i) { s_now += 200000; Input in = mk(0); in.r = &r; tick(in); }
        CHECK(state().step == RUN);                       // too few averages
        r = res(9, 4);
        s_now += 200000; Input in = mk(0); in.r = &r; tick(in);
        State s = state();
        CHECK(s.step == DONE);
        if (k == K_UNIT) { NEAR(s.value, 6, 0.001); CHECK(s.axis_used == 1); }
        else { NEAR(s.value, 3, 0.001); CHECK(s.axis_used == 2); }
        NEAR(s.r.axis[0].v_rms_mms, 2, 0.001); NEAR(s.r.axis[1].v_rms_mms, 6, 0.001); NEAR(s.r.axis[2].v_rms_mms, 3, 0.001);   // all three are kept
    }
}
TEST("Meas: a stick that is never still ends with an answer; a shaking machine (steady gravity) does not") {
    cancel();
    start(MAG, K_UNIT, 3, 5, s_now);
    const float a[3] = {0, 0, 1}, b[3] = {0, 0.5f, 0.87f};
    for (int i = 0; i < 700; ++i) {                       // moved again and again
        s_now += 200000;
        Input in = mk(50);
        const float *g = (i / 8) % 2 ? a : b;
        in.grav_ok = true, in.grav[0] = g[0], in.grav[1] = g[1], in.grav[2] = g[2];
        tick(in);
        if (state().step == FAILED) break;
    }
    CHECK(state().step == FAILED && state().hint == H_UNSTEADY && shown());
    cancel();
    start(SND, K_UNIT, 3, 5, s_now);                      // the casing shakes (the level jumps), the direction of gravity stays
    for (int i = 0; i < 80; ++i) {
        s_now += 200000;
        Input in = mk(i % 2 ? 80.f : 40.f);
        in.grav_ok = true, in.grav[2] = 1.f + (i % 2 ? 0.1f : -0.1f);
        tick(in);
    }
    CHECK(state().step == DONE);
}
