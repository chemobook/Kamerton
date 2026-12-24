#pragma once
// Microphone gain decision of the sound level meter, apart from the hardware so that it can be tested on a computer.
// The gain is an ES8311 analog step index (3 dB a step). `fixed` = a measurement, a background recording or a recorded
// background holds it: then nothing changes, whatever the signal does.
namespace gain {
constexpr int MAX = 10;
struct Ctl {
    int pga = 0;          // now
    int ref = 0;          // the calibrated setting: automatic never goes above it
    int quiet_blocks = 0;
};
constexpr int QUIET_BLOCKS = 20;   // ~2 s too quiet before one step up
constexpr float QUIET_DB = -30.f;  // block peak below this (dBFS) = too quiet

// manual: -1 automatic, else the wanted index. Returns the index to set (== c.pga when nothing changes).
inline int next(Ctl &c, bool over, float peak_db, bool fixed, int manual) {
    if (fixed) { c.quiet_blocks = 0; return c.pga; }
    if (manual >= 0) return manual < c.ref ? manual : c.ref;
    if (over && c.pga > 0) { c.quiet_blocks = 0; return c.pga >= 2 ? c.pga - 2 : 0; }
    if (!over && peak_db < QUIET_DB && c.pga < c.ref) {
        if (++c.quiet_blocks >= QUIET_BLOCKS) { c.quiet_blocks = 0; return c.pga + 1; }
        return c.pga;
    }
    c.quiet_blocks = 0;
    return c.pga;
}
}  // namespace gain
