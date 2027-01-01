#pragma once
// Standby (the stick): after minutes without use the screen dims and shows a quiet picture, the sensors
// stop and the processor slows down: the stick runs cooler and the battery lasts longer. Any button wakes it
// (that press does nothing else). Not during a measurement, a recording or a firmware update.
#include <cstdint>
#include <ctime>

namespace idle {
void keepalive();             // the open phone page is still there: the timer moves; on the battery never past 15 minutes after the last real use, on USB without a limit while the chip is under 65 C (idle_policy.h); does not wake
void touch();                 // someone uses the device (buttons, the phone page): the timer starts again, standby ends
bool active();                // in standby now
bool deep();                  // the light stub (on USB, after 10 minutes): radio off, screen off, 40..80 MHz
void tick(bool busy);         // from the UI task, about 20 times a second; busy = something must not be interrupted
int tip(int n);               // the tip to show on the standby screen, 0..n-1: changes by itself every 20 s or by next_tip()
void activity();              // the side button in standby: moves the switch-off, does not wake
void next_tip();              // the side button: the next tip (does not count as use: standby and deep standby go on)
uint32_t tip_seq();           // changes with every tip change: the screen redraws
bool time_known();            // the clock is set (from the phone, the RTC or the network)
bool local_time(struct tm &t);   // local time (TZ of the settings); false = unknown, show nothing
void set_time(int64_t epoch); // the phone says what time it is: sets the clock (and the RTC, where there is one)
float chip_c();               // chip temperature, °C (the sensor inside the processor); -1000 = unknown
int64_t since_use_us();       // how long since the last real use (button, command), us
int64_t standby_ms();         // how long standby has lasted, 0 = not in standby
}
