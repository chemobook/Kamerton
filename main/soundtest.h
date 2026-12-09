#pragma once
// Recognises the test sound from the Telegram bot (/sound) played through a speaker the
// device lies on: steady tones of 50, 80, 100, 159.2, 250 and 400 Hz, 15 s each, 16 s apart.
// A 50 Hz line held for 3 s followed by 80 Hz starts the test; each tone is looked for in its
// time window; at the end the result stays on the screen until a button is pressed.
// Only frequencies are judged: the level in mm/s depends on the speaker and the volume.
#include <cstdint>

#include "analysis.h"

namespace soundtest {
constexpr int STEPS = 6;
constexpr float TONES[STEPS] = {50.f, 80.f, 100.f, 159.2f, 250.f, 400.f};

enum Phase { IDLE, RUNNING, DONE };

struct Step {
    float set = 0, got = 0;   // got: mean of the matching peaks, 0 = not caught
    int hits = 0;
};

struct State {
    Phase phase = IDLE;
    int current = 0;           // tone playing now (RUNNING)
    Step steps[STEPS];
    int caught = 0;
    bool passed = false;       // all six caught
    const char *reason = "";   // why not, in the screen language ("" when passed)
};

// Called with every new analysis result.
void feed(const analysis::Result &r);
State state();
bool showing();                // RUNNING or the result on the screen
void dismiss();                // a button press closes the result (or stops a running test)
}  // namespace soundtest
