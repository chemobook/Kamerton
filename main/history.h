#pragma once
// History for the graph pages (the stick only): a background sampler keeps the last 10 minutes of the
// Magnetometer, the Vibration meter and the Sound level meter, one record a second, in PSRAM, plus the last seconds
// of the magnetometer live (20 a second). The tachometer keeps its own 3 minutes (tacho.h).
// The history of a function is kept while any page of that function is open and dropped when the user leaves it.
#include <cstdint>

#include "board.h"

namespace history {
constexpr bool AVAILABLE = !board::CARDPUTER;
constexpr int SECS = 600;        // seconds kept
constexpr int NOW_N = 232;       // live points of the magnetometer ("now": 11.6 s at 20 a second)
constexpr int NBANDS = 58;       // sound bands, 50 Hz .. 8 kHz on a log scale (soundmeter.h)
enum Func { MAG, VIB, SND, NF };

struct MagSec { float mn[3], mx[3], av[3]; bool ok; };   // gauss, zero point removed: min, max, mean of one second
struct VibSec { float v[3]; bool ok; };                  // mm/s RMS per sensor axis
struct SndSec { uint8_t db2[NBANDS]; bool ok; };         // band level, dB x 2

void start();                    // the sampler task; does nothing without PSRAM or on the Cardputer
bool ready();
void set_func(int f);            // the function now on the screen: Func, or -1 for any other; the others are dropped

// The last n seconds, oldest first, always n records (ok = false: no data for that second). `out` points
// at a buffer of the history's own (valid until the next call, UI task only).
int mag_sec(const MagSec *&out, int n);
int vib_sec(const VibSec *&out, int n);
int snd_sec(const SndSec *&out, int n);
// Magnetometer live: the newest n <= NOW_N points, oldest first, as x,y,z; returns how many there are.
int mag_now(float (*out)[3], int n);
}  // namespace history
