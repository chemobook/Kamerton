#pragma once
// Step-by-step measurement (the stick): what to measure -> how it stands -> the points one by one, each
// with a 10 s countdown, a measurement and a verdict -> a summary. No screens and no hardware here: the
// device's buttons and the web page both drive it with the same commands, ui.cpp and the page draw it.
// Directions: the stick lies with its long side along the shaft (or as the shaft setting says).
#include <cstdint>

#include "analysis.h"

namespace guide {

enum Kind : uint8_t { PUMP, ENGINE, UNIT, KINDS };
enum Step : uint8_t { CHOOSE, POSE, POINT, COUNT, MEASURE, RESULT, SUMMARY };
enum Hint : uint8_t { H_NONE, H_MOVED, H_ALONG, H_NO_SENSOR };   // moved during the countdown / turn the long side along the shaft
// What a step offers; a short press goes through them, a long one takes it.
enum Opt : uint8_t { O_PUMP, O_ENGINE, O_UNIT, O_HORIZ, O_VERT, O_BACK, O_GO, O_SKIP, O_FINISH, O_NEXT, O_AGAIN, O_NEW, O_NONE };

constexpr int MAX_POINTS = 4;
constexpr int COUNT_S = 10;

struct Point {
    bool done = false;
    float v = 0;                       // the headline: the largest radial velocity (all three on a unit), mm/s RMS
    float dir[3] = {-1, -1, -1};       // vertical (or the second horizontal one), across the shaft, along it; -1 = unknown
    uint8_t zone = 0;                  // analysis::Zone; 0 on engines and units: the pump norm is not for them
};

struct State {
    Step step = CHOOSE;
    Kind kind = PUMP;
    bool vertical = false;
    int point = 0;                     // index of the point in work
    int sel = 0;                       // the option under the cursor
    int left = 0;                      // seconds left of the countdown
    float progress = 0;                // of the measurement, 0..1
    Hint hint = H_NONE;
    Point pts[MAX_POINTS];
    float ab = 0, bc = 0, cd = 0;      // zone limits used
    uint32_t walk = 0;                 // goes up with every finished walk (the page saves it once)
};

State state();
int points(Kind k);                    // 4 on a pump (motor B, motor A, pump A, pump B), 2 on an engine (B, A), 1 on a unit
int options(const State &s, Opt out[3]);
int worst(const State &s);             // index of the worst measured point, -1 = none
// true: the press was used; false: past the last option of the first step (the device then shows its next page)
bool click(int64_t now_us);
void hold(int64_t now_us);
// A choice by name, from the web page; false if this step does not offer it.
bool choose(Opt o, int64_t now_us);
void cancel();                         // stops a countdown or a measurement
void reset();                          // back to the first step (the results of the last walk go)
// Every ~0.25 s with the latest result. need = spectra to average; shaft = the shaft setting. true: start a new
// measurement now (analysis::restart()).
bool tick(int64_t now_us, const analysis::Result &r, bool sensor_ok, int need, int shaft);
}  // namespace guide
