#pragma once
// Whether an open phone page keeps the stick out of standby. Pure function, tested on a computer.
#include <cstdint>

namespace idle {
constexpr int64_t KEEPALIVE_MAX_US = 15LL * 60000000;   // on the battery: never past 15 minutes after the last real use
constexpr float KEEPALIVE_HOT_C = 65.f;                 // on USB: above this chip temperature the 15-minute limit applies again
// real_us = last real use (0 = none yet), now_us = now, usb = external 5 V present, chip_c = chip temperature (-1000 = unknown).
// On USB the page with the graph keeps the stick awake without a limit (the work was measured at 54..58 C), unless the chip gets hot.
inline bool keepalive_ok(int64_t real_us, int64_t now_us, bool usb, float chip_c) {
    if (!real_us) return false;
    if (now_us - real_us <= KEEPALIVE_MAX_US) return true;
    return usb && chip_c < KEEPALIVE_HOT_C && chip_c > -100.f;
}
}  // namespace idle
