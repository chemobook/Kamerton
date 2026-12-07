#pragma once
// The internal I2C bus (BMI270, power chip, audio codec) is used by the
// sensor task, the button task and the display backlight. M5Unified does not
// lock it, so everything that talks to it takes this lock.
#include <atomic>
#include <mutex>

namespace bus {
inline std::recursive_mutex i2c;
inline std::atomic<int> battery{-1};       // percent, -1 unknown
inline std::atomic<bool> charging{false};
}
