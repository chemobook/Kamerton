#pragma once
// Acquisition: one task reads the sensor FIFOs and appends frames (x,y,z in g)
// to a 32 s ring buffer in PSRAM per sensor. Everything else (analysis, live
// stream, recordings) reads from the rings by absolute frame index, so a slow
// reader never disturbs sampling.
//
// Two channels: the internal BMI270 (always running: it is the fallback and
// the reference "foundation" sensor) and the external LIS3DSH (when chosen).
// Each channel measures its own sample rate and keeps a frame -> time map, so
// the two can be put on one time grid for coherence.
#include <cstdint>
#include <string>

#include "sensor.h"

namespace acq {

enum Channel : int { CH_INT = 0, CH_EXT = 1, CH_COUNT = 2 };

struct Status {
    bool running = false;
    std::string error;        // why the sensor is not running (Russian)
    sensor::Info info;
    float rate = 0;           // measured sample rate, Hz (crystal of the sensor)
    bool rate_exact = false; // the rate comes from frames produced over the ESP32 clock (else from the poll-by-poll estimate, a few seconds later)
    uint64_t frames = 0;      // total frames since this session started
    uint32_t overflows = 0;   // FIFO overflows (lost samples) this session
    uint32_t session = 0;     // bumps when the sensor (re)starts: readers reset
};

void start();
void pause(bool on);          // standby: stop the sensors (and start them again after)
Status status(int ch);
uint64_t head(int ch);        // index of the next frame to be written
uint32_t session(int ch);
float rate(int ch);           // measured rate (nominal until measured)
// Copy n frames starting at absolute index from (xyz interleaved).
// false: not written yet, already overwritten, or the session changed.
bool copy(int ch, uint64_t from, int n, float *out, uint32_t session);
// Time (esp_timer, us) when frame `frame` was sampled, from a smoothed
// frame -> time map. false until the channel has run for a moment.
bool frame_time(int ch, uint64_t frame, double &t_us);
// Frame index (fractional) sampled at time t_us.
bool frame_at(int ch, double t_us, double &frame);

// Which channel the measurement uses: the external sensor when it is chosen
// and running, otherwise the internal one.
int main_ch();
// "Both" chosen and both running: main = external, reference = internal.
bool dual();
// Sensor choice problem to show ("LIS3DSH не найден: работаю на встроенном").
std::string notice();
}  // namespace acq
