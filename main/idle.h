#pragma once
// Standby (the stick): after minutes without use the screen dims and shows a quiet picture, the sensors
// stop and the processor slows down: the stick runs cooler and the battery lasts longer. Any button wakes it
// (that press does nothing else). Not during a measurement, a recording or a firmware update.
#include <cstdint>

namespace idle {
void keepalive();             // the open phone page is still there: the timer moves, but never past 15 minutes after the last real use; does not wake
void touch();                 // someone uses the device (buttons, the phone page): the timer starts again, standby ends
bool active();
bool deep();                  // deep standby: radio off, screen off, 40..80 MHz (only when nobody is connected)                // in standby now
void tick(bool busy);         // from the UI task, about 20 times a second; busy = something must not be interrupted
float chip_c();               // chip temperature, °C (the sensor inside the processor); -1000 = unknown
int64_t since_use_us();       // how long since the last real use (button, command), us
int64_t standby_ms();         // how long standby has lasted, 0 = not in standby
}
