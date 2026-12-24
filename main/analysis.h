#pragma once
// Analysis task: takes overlapping blocks (50 %) from the sample ring, runs
// dsp::Analyzer and machine::Tracker and publishes the latest result for the
// screen and the web.
//
// Spectra in a result:
//   raw        what the main sensor sees;
//   effective  raw minus the recorded background (if switched on) and minus
//              the part coherent with the reference sensor ("both" sensors);
// pump figures (speed, lines, "without other machines") use the effective one.
#include <cstdint>
#include <string>
#include <vector>

#include "dsp.h"
#include "machine.h"
#include "orient.h"

namespace analysis {

enum Zone : uint8_t { ZONE_NONE = 0, ZONE_A, ZONE_B, ZONE_C, ZONE_D };

struct Result {
    uint32_t seq = 0;              // 0 = nothing yet
    int64_t time_us = 0;
    float rate = 0, df = 0, f_lo = 0, f_hi = 0, hf_lo = 0, enbw = 1.5f;
    int n = 0, averages = 0;
    int main_ch = 0;               // acq channel measured
    bool dual = false;             // reference sensor in use
    dsp::AxisMetrics axis[3];      // raw
    int worst = 0;                 // axis used for the headline (selected, else the worst radial, else the worst)
    orient::Axes ori;              // V / H / A of each sensor axis, from gravity and the shaft choice
    float grav[3] = {};            // mean acceleration per axis, g (gravity)
    float v_rms = 0;               // headline velocity, raw (ISO), mm/s
    Zone zone = ZONE_NONE;         // none while overloaded, unless it is D even so
    bool overload = false;         // the sensor hit its range lately: the figures are too low
    // Zone limits in use (mm/s RMS): from the active pump's passport, else the settings.
    float iso_ab = 0, iso_bc = 0, iso_cd = 0;
    const char *iso_name = "";     // short code, see iso_norm() in norm.h
    float v_eff[3] = {};           // velocity of the effective spectrum (background / coherence removed)
    bool bg_have = false, bg_sub = false, bg_match = false;
    float coh_1x = 0;              // gamma^2 at the pump 1x (headline axis)
    int coh_blocks = 0;
    machine::Output mo;            // speed, mains, lines, pump-only figures
    std::vector<float> spectrum[3];   // line RMS, g (only filled when asked)
    std::vector<float> clean[3];      // line RMS after coherence removal (dual)
    std::vector<float> coh[3];        // gamma^2 (dual)
};

struct BgInfo {
    bool have = false, recording = false, sub = false, match = false;
    float seconds = 0, progress = 0;   // progress 0..1 while recording
    float df = 0;
    int bins = 0;
};

void start();
// Copy of the latest result. with_spectrum = false skips the big arrays.
Result latest(bool with_spectrum);
// Velocity (mm/s RMS) of the strongest line within ±2 lines of hz, worst axis; -1 = no spectrum.
// Reads the spectrum in place: no copy of the big arrays (the Cardputer has no room for one).
float line_velocity(float hz);
// The web's spectrum packet built straight from the latest result (no copy of it):
//   'S', count, u16 bins, f32 df, f32 rate, u32 seq, count*bins f32. Empty if there is none.
std::vector<uint8_t> spectrum_packet();
uint32_t seq();
bool released();                    // idle: the sound level meter may run
float *borrow(size_t floats);       // the idle analysis's work block (Cardputer), or nullptr
void idle(bool on);                // stop analysing for now (memory for the sound level meter on the Cardputer)
void freeze(bool on);              // keep showing the current result
bool frozen();
void restart();                    // drop the averages (after moving the sensor)
const char *zone_name(Zone z);

// Background ("фон"): average of the spectrum over some seconds, kept in RAM.
void bg_record(float seconds);
void bg_clear();
void bg_subtract(bool on);
BgInfo bg_info();
// Line RMS (g) per axis, as sent to the browser / restored from it.
bool bg_get(std::vector<float> line[3], float &df, float &seconds);
bool bg_put(const std::vector<float> line[3], float df, float seconds);
}  // namespace analysis
