#pragma once
// Battery: charge level, low-battery protection.
//  * At boot, before Wi-Fi, the sensor and a bright screen: an empty battery
//    without USB power shows "charge me" and switches the stick off; with USB
//    power but a battery too weak to carry Wi-Fi (or after brown-outs) the
//    stick only charges, with a dim screen, until the battery recovers.
//  * While running: a warning when low, a clean shutdown when empty.
//  * Percent from a Li-ion discharge curve, filtered, not from a straight line.
#include <cstdint>

namespace power {
struct State {
    int mv = 0;            // battery voltage, filtered [mV], 0 = unknown
    int pct = -1;          // charge level, -1 = unknown
    bool usb = false;      // external 5 V present
    bool charging = false;
    bool low = false;      // warn: time to charge
    bool shutting_down = false;
};

// Call right after M5.begin(). May not return (switches the stick off, or
// waits for the battery to charge and restarts).
void boot_check();
// Call every few seconds with the internal I2C bus locked.
void poll();
State state();
// Switches the stick off for good (settings saved, backlight off, the power chip cuts the battery); the power key starts it again.
[[noreturn]] void shutdown(const char *why);
const char *brownout_note();   // non-empty if the last restarts were brown-outs
}
