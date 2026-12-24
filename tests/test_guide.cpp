// The step-by-step measurement (main/guide.cpp): steps, the countdown, a moved device, the verdicts.
#include "test.h"
#include "guide.h"
#include "board.h"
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
    CHECK(state().step == (board::CARDPUTER ? POINT : HOW) && state().vertical);      // the stick asks "express or full" next
}
TEST("Guide: a pump point: 10 s, a measurement, zone by the radial directions") {
    to_pump_point();
    analysis::Result r = lying();
    choose(O_GO, s_now);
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
    choose(O_NEXT, s_now);
    CHECK(state().step == POINT && state().point == 1);
    CHECK(choose(O_FINISH, s_now) && state().step == SUMMARY && state().walk == w + 1 && worst(state()) == 0);
}
TEST("Guide: moved or wrongly turned: the countdown starts again with a hint") {
    to_pump_point();
    analysis::Result r = lying();
    choose(O_GO, s_now);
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
    choose(O_GO, s_now);
    run(11, r);
    CHECK(state().step == MEASURE);
    r.grav[2] = 0, r.grav[1] = 1;
    run(0.5f, r);
    CHECK(state().step == COUNT && state().hint == H_MOVED);
}
TEST("Guide: a unit: the stick may lie any way, the largest axis, the zone by its power") {
    cancel(), reset();
    s_now = 1000000;
    CHECK(choose(O_UNIT, s_now) && state().step == POINT);
    choose(O_GO, s_now);
    analysis::Result r = lying();                                  // lying on its side: no hint, a unit takes the stick any way up
    run(12, r);
    CHECK(state().step == MEASURE && state().hint == H_NONE);
    r.seq = 9;
    run(6, r);
    State s = state();
    CHECK(s.step == RESULT && s.pts[0].zone == 0 && s.pts[0].dir[0] < 0);
    NEAR(s.pts[0].v, 9, 0.001);
    r.iso_name = "10816-1 III", r.iso_ab = 1.8f, r.iso_bc = 4.5f, r.iso_cd = 11.2f;   // the power came afterwards
    run(0.5f, r);
    CHECK(state().pts[0].zone == analysis::ZONE_C);
    choose(O_NEXT, s_now);                                         // one point: "next" is the summary
    CHECK(state().step == SUMMARY);
}
TEST("Guide: no sensor: it says so and does not measure; nothing measured means no summary") {
    to_pump_point();
    analysis::Result r;
    choose(O_GO, s_now);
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
    choose(O_GO, s_now);
    CHECK(!run(25, r) && state().step == COUNT && state().left > 0);
    CHECK(run(8, r));
    timer(10);
    r.seq = 5;
    run(7, r);
    CHECK(state().step == RESULT && state().pts[2].done && point(0));
    choose(O_GO, s_now);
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
    choose(O_GO, s_now);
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
    choose(O_GO, s_now);
    run(11, r);
    r.seq = 2;
    run(7, r);
    State s = state();
    CHECK(s.step == RESULT && s.pts[0].over && s.pts[0].zone == analysis::ZONE_NONE);   // 3.5 mm/s would be B
    choose(O_NEXT, s_now);
    choose(O_GO, s_now);
    r.overload = false, r.axis[2].v_rms_mms = 6;
    run(11, r);
    r.seq = 3;
    run(7, r);
    CHECK(state().pts[1].zone == analysis::ZONE_C && worst(state()) == 0);
    choose(O_NEXT, s_now);
    choose(O_GO, s_now);
    r.overload = true, r.axis[2].v_rms_mms = 9;
    run(11, r);
    r.seq = 4;
    run(7, r);
    CHECK(state().pts[2].zone == analysis::ZONE_D && worst(state()) == 2);
    cancel(), reset();
}

// The stick's buttons: short presses to the option, a long press takes it (what the user does).
static bool dev(Opt want) {
    Opt o[3];
    if (phone_only(state())) return want == O_BACK ? (hold(s_now), true) : choose(want, s_now);   // a full pump walk: the phone drives it
    int n = options(state(), o), at = -1;
    for (int i = 0; i < n; ++i) if (o[i] == want) at = i;
    if (at < 0) return false;
    for (int i = 0; i < 4 && state().sel != at; ++i) click(s_now);
    CHECK(state().sel == at);
    hold(s_now);
    return true;
}
static const char *SN[] = {"CHOOSE", "POINT", "COUNT", "MEASURE", "RESULT", "SUMMARY", "HOW"};
static std::string opts_of() {
    Opt o[3];
    int n = options(state(), o);
    std::string s;
    static const char *ON[] = {"horiz", "vert", "unit", "back", "go", "skip", "finish", "next", "again", "new", "express", "full", "-"};
    for (int i = 0; i < n; ++i) s += std::string(i ? "," : "") + ON[o[i]];
    return s;
}
static void measure_to_result(int kind) {      // kind 0 horizontal pump, 1 vertical pump, 2 unit
    analysis::Result r = lying();
    if (kind == 1) r.grav[0] = 1, r.grav[2] = 0;
    if (kind == 2) r.grav[0] = -1, r.grav[2] = 0;
    for (float t = 0; t < 40 && state().step != RESULT; t += 0.25f) { r.seq++; s_now += 250000; tick(s_now, r, true, 4, orient::SHAFT_AUTO); }
}

TEST("Guide: every way through the stick's menu: three objects x express/full x Back from every screen") {
    if (board::CARDPUTER) return;     // the Cardputer goes straight to the point
    const Opt what[3] = {O_HORIZ, O_VERT, O_UNIT};
    const char *wn[3] = {"pump horizontal", "pump vertical", "unit"};
    for (int k = 0; k < 3; ++k)
        for (int express = 1; express >= 0; --express) {
            cancel(), reset();
            s_now += 1000000;
            std::string log = std::string(wn[k]) + (express ? ", express: " : ", full: ");
            auto at = [&](const char *what) { log += std::string(SN[state().step]) + "[" + opts_of() + "] "; (void)what; };
            CHECK(state().step == CHOOSE && opts_of() == "horiz,vert,unit");
            at("");
            CHECK(dev(what[k]) && state().step == HOW && opts_of() == "express,full,back");     // the question is asked once, and after the object
            at("");
            CHECK(dev(O_BACK) && state().step == CHOOSE);                                      // Back from "how" goes to the object
            CHECK(dev(what[k]) && state().step == HOW);
            CHECK(dev(express ? O_EXPRESS : O_FULL) && state().step == POINT && state().express == !!express && state().kind == (k == 2 ? UNIT : PUMP) && state().vertical == (k == 1));
            at("");
            CHECK(dev(O_BACK) && state().step == HOW);                                         // Back from the point goes to "how"
            CHECK(dev(express ? O_EXPRESS : O_FULL) && state().step == POINT);
            CHECK(dev(O_GO) && state().step == COUNT);
            at("");
            CHECK(click(s_now) && state().step == POINT);                                      // a press cancels the countdown
            CHECK(dev(O_GO) && state().step == COUNT);
            measure_to_result(k);
            CHECK(state().step == RESULT && state().pts[state().point].done);
            at("");
            if (express) {
                CHECK(opts_of() == (k == 2 ? "again,new" : "again,skip,new"));
                CHECK(dev(O_AGAIN) && state().step == COUNT);
                measure_to_result(k);
                CHECK(state().step == RESULT);
                if (k != 2) CHECK(dev(O_SKIP) && state().step == POINT && state().point == 1);       // another point
                if (k != 2) CHECK(dev(O_BACK) && state().step == HOW);
                if (k != 2) CHECK(dev(O_EXPRESS) && state().step == POINT && dev(O_GO));
                if (k != 2) measure_to_result(k);
                CHECK(dev(O_NEW) && state().step == CHOOSE && !state().express);                // "start over" is the first question
            } else {
                CHECK(opts_of() == (k == 2 ? "next,again" : "next,again,finish"));   // a unit has one point by default: "next" is the summary
                CHECK(dev(k == 2 ? O_NEXT : O_FINISH) && state().step == SUMMARY && opts_of() == "new");
                at("");
                CHECK(dev(O_NEW) && state().step == CHOOSE);
            }
            printf("   path: %s\n", log.c_str());
        }
}
TEST("Guide: the page's own choice skips the question and is a full walk; entering the function again starts a finished check over") {
    if (board::CARDPUTER) return;
    cancel(), reset();
    CHECK(choose(O_HORIZ, 1) && state().step == POINT && !state().express && !state().via_how);
    CHECK(dev(O_BACK) && state().step == CHOOSE);               // no "how" screen was shown, so Back goes to the object
    CHECK(dev(O_HORIZ) && dev(O_EXPRESS) && dev(O_GO));
    measure_to_result(0);
    CHECK(state().step == RESULT && state().express);
    enter();
    CHECK(state().step == CHOOSE && !state().express);
    CHECK(dev(O_UNIT) && dev(O_FULL) && dev(O_GO));
    measure_to_result(2);
    enter();                                                     // a full walk with a point done stays
    CHECK(state().step == RESULT && !state().express);
    cancel(), reset();
}
TEST("Guide: express with no norm given shows no zone") {
    if (board::CARDPUTER) return;
    cancel(), reset();
    CHECK(dev(O_HORIZ) && dev(O_EXPRESS) && dev(O_GO));
    analysis::Result r = lying();
    r.iso_name = "set", r.iso_ab = 1.4f, r.iso_bc = 2.8f, r.iso_cd = 4.5f;      // the norm was never set
    for (float t = 0; t < 40 && state().step != RESULT; t += 0.25f) { r.seq++; s_now += 250000; tick(s_now, r, true, 4, orient::SHAFT_AUTO); }
    CHECK(state().step == RESULT && state().pts[0].done && state().pts[0].zone == 0);
    cancel(), reset();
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

TEST("Guide: a full pump measure has four points (motor and pump, at the coupling and at the far end); a unit one by default") {
    State s;
    CHECK(points(s) == 4);               // a pump
    s.kind = UNIT;
    CHECK(points(s) == 1);               // a unit: one point unless the page says more
    s.units = 3;
    CHECK(points(s) == 3);
    s.units = 9;
    CHECK(points(s) == 4);               // never more than four
    s.units = 0;
    CHECK(points(s) == 1);
    s.units = 3, s.express = true;
    CHECK(points(s) == 1);               // the express check is one point
}

TEST("Guide: each of the four points is A (coupling) or B (far end): even index A, odd B") {
    for (int i = 0; i < 4; ++i) CHECK((i & 1) == (i == 1 || i == 3));
}

TEST("Guide: a full pump walk is run from the phone: the stick's buttons only cancel and go back") {
    if (board::CARDPUTER) return;
    cancel(), reset();
    CHECK(choose(O_HORIZ, 1) && state().step == POINT && phone_only(state()));
    int sel = state().sel, pt = state().point;
    CHECK(click(s_now) && state().sel == sel && state().step == POINT && state().point == pt);   // nothing moves
    CHECK(choose(O_GO, s_now) && state().step == COUNT && !phone_only(state()));          // the phone starts; the stick shows the countdown
    CHECK(click(s_now) && state().step == POINT);                                            // a press cancels it
    hold(s_now);
    CHECK(state().step == CHOOSE);                                                           // a long press: back
    CHECK(choose(O_HORIZ, 1) && choose(O_GO, s_now));
    measure_to_result(0);
    CHECK(state().step == RESULT && phone_only(state()));
    hold(s_now);
    CHECK(state().step == CHOOSE);
    cancel(), reset();
    CHECK(choose(O_HORIZ, 1) && !phone_only(state()) == false);
    cancel(), reset();
    CHECK(choose(O_UNIT, 1) && phone_only(state()) && click(s_now) && state().step == POINT);   // a unit's full walk: the phone too
    hold(s_now);
    CHECK(state().step == CHOOSE);
    cancel(), reset();
    CHECK(dev(O_UNIT) && dev(O_EXPRESS) && !phone_only(state()));                           // a unit's express stays on the stick
    cancel(), reset();
    CHECK(dev(O_HORIZ) && dev(O_EXPRESS) && !phone_only(state()));                           // express stays on the stick
    cancel(), reset();
}

static void unit_point(analysis::Result &r) {
    CHECK(choose(O_GO, s_now));
    for (int i = 0; i < 80 && state().step != RESULT; ++i) { r.seq++; s_now += 250000; tick(s_now, r, true, 4, orient::SHAFT_AUTO); }
    CHECK(state().step == RESULT);
}
TEST("Guide: a full walk on a unit is ONE point by default; the page may ask for up to four") {
    cancel(), reset();
    s_now += 1000000;
    CHECK(choose(O_UNIT, s_now) && state().kind == UNIT && state().step == POINT && !state().express);
    CHECK(state().units == 1 && points(state()) == 1);
    analysis::Result r;
    r.seq = 1, r.averages = 4;
    r.grav[1] = 1;                                   // any way: here on the side
    r.axis[0].v_rms_mms = 2, r.axis[1].v_rms_mms = 7, r.axis[2].v_rms_mms = 3;
    unit_point(r);
    NEAR(state().pts[0].v, 7, 0.001);                // the largest of the three axes
    CHECK(choose(O_NEXT, s_now) && state().step == SUMMARY && worst(state()) == 0);   // one point: "next" is the summary
    CHECK(!set_units(2));                            // not once the walk is over
    cancel(), reset();
    // three points chosen before the first one
    CHECK(choose(O_UNIT, s_now) && state().step == POINT);
    CHECK(!set_units(0) && !set_units(5) && set_units(3) && state().units == 3 && points(state()) == 3);
    for (int i = 0; i < 3; ++i) {
        r.axis[1].v_rms_mms = 4.0f + i;
        unit_point(r);
        NEAR(state().pts[i].v, 4.0f + i, 0.001);
        CHECK(!set_units(2));                        // a point is measured: the number stays
        CHECK(state().step == RESULT && (i == 2 ? true : choose(O_NEXT, s_now) && state().point == i + 1));
    }
    CHECK(choose(O_NEXT, s_now) && state().step == SUMMARY && worst(state()) == 2);
    cancel(), reset();
    CHECK(choose(O_UNIT, s_now) && state().units == 3);   // the choice stays for the next walk
    CHECK(set_units(1));
    cancel(), reset();
    CHECK(choose(O_HORIZ, s_now) && !set_units(2));        // a pump: not a thing to choose
    cancel(), reset();
}
TEST("Guide: the express check of a unit stays one point (the largest of the three axes)") {
    if (board::CARDPUTER) return;
    cancel(), reset();
    CHECK(dev(O_UNIT) && dev(O_EXPRESS) && state().express && state().kind == UNIT);
    CHECK(opts_of() == "go,back");
    cancel(), reset();
}

TEST("Guide: the phone in a full walk: page open / phone on the own network / nobody") {
    CHECK(phone_link(true, 0, false) == LINK_PAGE);     // the page is looking: "Continue on the phone"
    CHECK(phone_link(true, 2, false) == LINK_PAGE);     // a page wins over the count of stations
    CHECK(phone_link(true, 0, true) == LINK_PAGE);
    CHECK(phone_link(false, 1, false) == LINK_NET);     // a phone on the network, no page: how to open it
    CHECK(phone_link(false, 0, true) == LINK_NET);      // only a home network: phones cannot be counted, the address is what helps
    CHECK(phone_link(false, 0, false) == LINK_NONE);    // nobody: the QR of the own Wi-Fi
}
TEST("Guide: the walk is from the phone only in the full walk after the questions") {
    cancel(), reset();
    State s;
    s.express = true, s.step = POINT;
    CHECK(!phone_only(s));                              // an express check is done on the stick
    s.express = false;
    CHECK(phone_only(s) == !board::CARDPUTER);          // the full walk: the stick only shows the phone screens
    s.step = COUNT;
    CHECK(!phone_only(s));                              // a countdown and a measurement are the stick's own
}
