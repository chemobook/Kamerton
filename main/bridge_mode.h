#pragma once
// The "Bridge" mode (the stick): a long continuous measurement of the ship's motion. It is switched on only by a command
// from the browser (the Bridge tab); the buttons of the stick never lead into it. While it is on:
//  - no standby screen and no automatic switching off (the measurement must not be interrupted);
//  - after 5 minutes without a press the screen dims (less heat), the measurement goes on;
//  - a short press changes nothing that matters, a long press of the big button leaves the mode; so does the browser.
// The protection against a fully empty battery stays (power.cpp saves the settings before it switches off).
// Header only: the policy below is tested on a computer.
#include <atomic>
#include <cstdint>

namespace bridge {
inline std::atomic<bool> &mode_flag() {
    static std::atomic<bool> f{false};
    return f;
}
inline bool mode() { return mode_flag().load(); }
inline void set_mode(bool on) { mode_flag() = on; }

constexpr int64_t MODE_DIM_AFTER_US = 5LL * 60 * 1000000;

// May the stick go to its standby screen / switch itself off now? Never in the Bridge mode.
inline bool standby_allowed(bool in_mode, bool busy) { return !in_mode && !busy; }
// Is the screen dimmed now (no press for 5 minutes in the Bridge mode)?
inline bool dim_now(bool in_mode, int64_t since_use_us) { return in_mode && since_use_us > MODE_DIM_AFTER_US; }

enum class Key : uint8_t { NONE, NEXT_PAGE, EXIT };
// What a button does while the mode is on: the big button (front) short = the next bridge screen, long = leave the mode;
// the side button does nothing (it would leave the Bridge screens).
inline Key key_in_mode(bool front, bool hold) {
    if (!front) return Key::NONE;
    return hold ? Key::EXIT : Key::NEXT_PAGE;
}
}  // namespace bridge
