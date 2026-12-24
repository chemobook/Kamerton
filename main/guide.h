#pragma once
// Step-by-step measurement (the stick): what to measure -> the points one by one, each with a countdown,
// a measurement and a verdict -> a summary. On a pump as many points as can be reached, better all four. No screens and no hardware here: the
// device's buttons and the web page both drive it with the same commands, ui.cpp and the page draw it.
// Directions: on a pump the stick lies with its long side along the shaft (or as the shaft setting says);
// on a unit it is always fixed upright, the USB port down, the screen to the user.
#include <cstdint>

#include "analysis.h"

namespace guide {

enum Kind : uint8_t { PUMP, UNIT, KINDS };
enum Step : uint8_t { CHOOSE, POINT, COUNT, MEASURE, RESULT, SUMMARY, HOW };   // HOW = express or full (the stick only); last so that the numbers the page knows stay
enum Hint : uint8_t { H_NONE, H_MOVED, H_ALONG, H_NO_SENSOR, H_UPRIGHT };
// moved during the countdown / turn the long side along the shaft / the sensor is silent / a unit: upright, the USB down
// What a step offers; a short press goes through them, a long one takes it.
enum Opt : uint8_t { O_HORIZ, O_VERT, O_UNIT, O_BACK, O_GO, O_SKIP, O_FINISH, O_NEXT, O_AGAIN, O_NEW, O_EXPRESS, O_FULL, O_NONE };

constexpr int MAX_POINTS = 4;
constexpr int COUNT_S = 10;            // the countdown unless the page asks for another one

struct Point {
    bool done = false;
    float v = 0;                       // the headline: the largest radial velocity (all three on a unit), mm/s RMS
    float dir[3] = {-1, -1, -1};       // vertical (or the second horizontal one), across the shaft, along it; -1 = unknown
    uint8_t zone = 0;                  // analysis::Zone; 0 on a unit of unknown power, or if overloaded (unless D)
    bool over = false;                 // the sensor hit its range: the velocity is too low
    // The magnetometer at the same point (stick only, only if it is on the header and not switched off for this walk):
    // averages over the measurement. A reference, not a verdict.
    bool mag = false;
    float mag_b = 0, mag_ac = 0, mag_hz = 0;   // gauss, gauss RMS of the varying part, mains frequency (0 = none)
};

struct State {
    Step step = CHOOSE;
    Kind kind = PUMP;
    bool vertical = false;
    int point = 0;                     // index of the point in work
    int sel = 0;                       // the option under the cursor
    int count_s = COUNT_S;             // the countdown: 10, or 30 / 60 for a machine that is started only for a short while
    int left = 0;                      // seconds left of the countdown
    float progress = 0;                // of the measurement, 0..1
    Hint hint = H_NONE;
    Point pts[MAX_POINTS];
    float ab = 0, bc = 0, cd = 0;      // zone limits used
    bool express = false;              // the express check: one point of the user's choice, no summary, no saving
    bool via_how = false;              // the stick asked "express or full": "Back" goes there
    uint32_t walk = 0;                 // goes up with every finished walk (the page saves it once)
    int units = 1;                     // a full walk on a unit: how many points the page chose (1..4, one by default; kept between walks)
};

State state();
int points(const State &s);            // 4 on a pump (motor at the coupling, motor far end, pump at the coupling, pump far end); on a unit 1 (express) or the number the page chose, 1 by default
bool set_units(int n);                 // the page: points of a full walk on a unit, 1..4; not once a point is measured; false: not now
int options(const State &s, Opt out[3]);
// A full walk (a pump or a unit) on the stick is run from the phone: the stick's buttons then only cancel a running measurement or go back.
bool phone_only(const State &s);
// What the stick says about the phone in a full walk (what it can know, and no more):
//   LINK_PAGE: the device page is open and looking (it asked the state in the last seconds): "Continue on the phone";
//   LINK_NET:  no page, but a phone is on the own network (stations > 0), or the stick is only on a home network where
//              no phones can be counted (sta_only): how to open the page (a QR with its address);
//   LINK_NONE: nobody: the QR of the own Wi-Fi.
// Not told apart: a phone on a home network next to a stick that also keeps its own one (the stick does not see those).
enum Link : uint8_t { LINK_NONE, LINK_NET, LINK_PAGE };
Link phone_link(bool page_open, int ap_stations, bool sta_only);
int worst(const State &s);             // index of the worst measured point, -1 = none
// true: the press was used; false: past the last option of the first step (the device then shows its next page)
bool click(int64_t now_us);
void hold(int64_t now_us);
// A choice by name, from the web page; false if this step does not offer it.
bool choose(Opt o, int64_t now_us);
// The Magnetometer in the pump measurement: fed every ~50 ms with what it reads (valid = a field is known), and
// switched off for the whole walk when the page's box "no magnetometer record needed" is ticked.
void mag_feed(bool valid, float b, float ac, float hz);
void mag_skip(bool skip);
// The stick entered the function again from another one: an express check or a walk with nothing in it starts from the first question.
void enter();
bool mag_skipped();
bool point(int i);                     // go to this point of the pump (the page); false: not now
void timer(int seconds);               // the length of the countdown, 5..120 s
void cancel();                         // stops a countdown or a measurement
void reset();                          // back to the first step (the results of the last walk go)
// Every ~0.25 s with the latest result. need = spectra to average; shaft = the shaft setting. true: start a new
// measurement now (analysis::restart()).
bool tick(int64_t now_us, const analysis::Result &r, bool sensor_ok, int need, int shaft);
}  // namespace guide
