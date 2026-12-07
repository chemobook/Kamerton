#pragma once
// Crash protection, in the spirit of Mefodiy-2 "safe_mode":
//  * a new firmware from the web panel is confirmed only after 60 s of normal
//    work; if it crashes before that, the bootloader returns to the old one;
//  * three quick crashes in a row start "safe mode": no sensor, no analysis,
//    only Wi-Fi + web panel, so the stick can always be repaired;
//  * the reason of the last restart (and crash location) is kept for the UI.
#include <string>

namespace safe_boot {
bool begin();                 // call first in app_main; returns true = safe mode
bool safe_mode();
void tick();                  // call every second
std::string last_reset();     // human readable, Russian
std::string crash_info();     // task + PC of the last crash from the core dump
}
