#pragma once
// One measurement for every sensor, driven from the browser (the device card): "hands off" countdown -> the stick waits
// until it is still -> the averages start from zero -> a measurement window -> the result. The page takes the figure ONLY
// from here (state.meas in /api/state). The state machine has no screens and no hardware: ui.cpp feeds it and draws it.
// Vibration follows the rules of the step-by-step test (guide.cpp): a moved stick restarts the countdown, the analysis is
// restarted at the start of the measurement, the result is the first one with enough averages that was made after that.
#include <cstdint>

#include "analysis.h"

namespace meas {

enum Sensor : uint8_t { VIB, RPM, SND, MAG, SENSORS };
enum Step : uint8_t { IDLE, COUNT, RUN, DONE, CANCELLED, FAILED };   // the numbers the page knows (0..5)
enum Hint : uint8_t { H_NONE, H_MOVED, H_NO_SENSOR, H_NO_DATA, H_UNSTEADY, H_SAT };   // sat: the field sensor was saturated (a magnet too close), nothing could be measured
//   // unsteady: it was moved again and again, no calm came in MAX_WAIT_S
enum Kind : uint8_t { K_UNIT, K_MOTOR };   // vibration only: a unit = the largest of the three axes, no zone; a motor = the worst radial axis, with a zone

constexpr int COUNT_S = 5;         // "hands off" for the sound, the speed and the field
constexpr int VIB_COUNT_S = 10;    // and for the vibration (as in the step-by-step test)
constexpr int WINDOW_S = 10;       // the window of the averages
constexpr int SKIP_S = 2;          // the first seconds of the window are not counted (the touch of the button, the hand leaving)
constexpr int MIN_COUNT_S = 3, MAX_COUNT_S = 120, MIN_WINDOW_S = 3, MAX_WINDOW_S = 60;
constexpr int64_t SHOWN_US = 90LL * 1000000;   // a finished result stays on the stick this long (or until a button)
constexpr int MAX_WAIT_S = 120;    // from the start: a stick that is never still (held in a hand) ends with "unsteady", it does not wait for ever
constexpr int CH = 6;

struct Input {
    int64_t now_us = 0;
    bool sensor_ok = false;        // the sensor gives data at all
    bool valid = false;            // this sample counts (a mark seen, a field known, ...)
    float ch[CH] = {};             // sound: dB(A), cavitation, bearings, impacts. speed: rpm. field: |B|, x, y, z, ac, hz (gauss, Hz)
    bool flag_a = false, flag_b = false;   // field: AC type, saturated. speed: echo now
    float extra0 = 0, extra1 = 0;  // speed: revolutions counted, spread (rpm)
    bool grav_ok = false;          // the stick's own gravity vector is fresh (the stick: while its sensor runs)
    float grav[3] = {};
    const analysis::Result *r = nullptr;   // vibration: the latest result
    int need = 4;                  // vibration: spectra to average
    int shaft = 3;                 // the shaft setting (orient.h)
};

struct State {
    uint32_t seq = 0;              // goes up with every start: the page saves a result once
    Sensor sensor = VIB;
    Step step = IDLE;
    Hint hint = H_NONE;
    Kind kind = K_UNIT;
    bool shown = false;            // the stick shows the screen
    int count_s = COUNT_S, left = 0;
    int seconds = WINDOW_S;        // the length of the window (vibration: what it really took)
    float progress = 0;
    int n = 0;                     // samples that went into the figure
    float value = 0;               // the headline: dB(A) (the equivalent level), rpm, gauss, mm/s
    float sd = 0, vmin = 0, vmax = 0;   // spread of the samples of the first channel (vibration: none)
    float mean[CH] = {};           // means of the channels
    bool flag_a = false, flag_b = false;
    float extra0 = 0, extra1 = 0;
    int axis_used = -1;            // vibration: the sensor axis the headline comes from
    float turn_max = 0;            // the largest turn of the stick (degrees) against its resting vector since the start: what the judge of "moved" saw
    int moves = 0;                 // how many times it counted "moved"
    bool over = false;             // vibration: the sensor hit its range
    analysis::Result r;            // vibration: the result the figure comes from
};

State state();
bool active();                     // a countdown or a window is running
bool shown();                      // the stick shows its screen
// false: one is running already, or the arguments are wrong. count_s / seconds 0 = the defaults.
bool start(Sensor s, Kind k, int count_s, int seconds, int64_t now_us);
void cancel();                     // stops a running one: nothing is taken, the screen goes
void dismiss();                    // a button on the stick: stops a running one, or just takes the result off the screen (it stays in the state)
// Every ~0.2 s while shown() or active(). true: start the analysis from zero now (analysis::restart()).
bool tick(const Input &in);
}  // namespace meas
