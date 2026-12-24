// The side button's circle of functions (main/funcs.h): the step-by-step test and, on the stick, the inclinometer are never in it.
#include "test.h"
#include "funcs.h"

TEST("Functions: the step-by-step vibration test is never on the buttons; on the stick the inclinometer is not either") {
    for (int cp = 0; cp < 2; ++cp)
        for (int v = 0; v < 2; ++v)
            for (int t = 0; t < 2; ++t)
                for (int n = 0; n < 2; ++n)
                    for (int m = 0; m < 2; ++m) CHECK(!funcs::on_buttons(funcs::STEP_TEST, cp, v, t, n, m));
    // the stick: settings, vibration, tachometer, magnetometer, sound level meter; no inclinometer, no network, no step test
    const bool stick[8] = {true, true, true, false, true, false, true, false};
    for (int f = 0; f < 8; ++f) CHECK(funcs::on_buttons(f, false, true, true, false, true) == stick[f]);
    // the Cardputer: vibration/tachometer/magnetometer absent, the inclinometer and the network on
    const bool cardputer[8] = {false, false, true, true, true, true, false, false};
    for (int f = 0; f < 8; ++f) CHECK(funcs::on_buttons(f, true, false, false, true, false) == cardputer[f]);
}
