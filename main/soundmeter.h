#pragma once
#include <cstdint>
// Sound level meter: the built-in microphone (ES8311 codec on both the M5StickS3 and the Cardputer ADV).
// Runs only while its screen is shown. Every ~0.06 s a 1024-sample block (the Cardputer: 512 when two pages are open or memory is short) at 16 kHz is analysed:
//   level     A-weighted level, a guide only (the microphone is not calibrated: about ±5 dB);
//   cavitation  how broadband and flat the 1-7 kHz noise is (cavitation hiss);
//   bearings  share of the 3-8 kHz band in the sound (friction, bearing noise);
//   impacts   kurtosis of the high-passed signal (knocks, rattling).
// The engine-room background can be recorded with the front button and is then subtracted.
#include <cstdint>
namespace soundmeter {
constexpr int NBANDS = 58;   // spectrum bands for the graph page: 50 Hz .. 8 kHz (half the 16 kHz sample rate), log scale
float band_pos(float hz);    // where a frequency lies on that axis, 0..NBANDS (fractional)
void enable(bool on);     // the screen turns it on and off
bool enabled();
bool active();                      // the microphone and its buffers are (still) in use

struct State {
    bool running = false;        // the microphone gives data
    int fft_n = 0;               // block size: 1024 (15.6 Hz a line) or 512 (31 Hz: the Cardputer with two pages open or little memory)
    float dba = 0;               // A-weighted level, dB
    float cav = 0, bear = 0, imp = 0;   // 0..1 each
    bool bg = false;             // a background is subtracted
    int waiting = 0;             // s before the background recording starts (the click of the button must not get into it)
    bool learning = false;       // the background is being recorded now
    bool quiet = false;          // too quiet for the bars to mean anything
    bool over = false;           // the signal clips (converter, or the microphone itself): the figures read too low
    bool too_loud = false;       // it clips at the lowest gain: nothing more can be done, the level cannot be measured
    bool probing = false;        // the first ~1.5 s after opening: the gain is being chosen
    bool gain_auto = true;
    int gain_db = 0;             // analog gain of the microphone now
    int gain_max_db = 0;         // ... up to which the slider goes (the calibrated setting); 0 = nothing to adjust
    float peak_db = -120.f;      // block peak, dB below full scale
    // How long process() takes per block (EMA, us) and how many blocks/frames it has made: where the time goes
    int proc_us = 0, proc_fft_us = 0, proc_fine_us = 0, proc_bands_us = 0, proc_max_us = 0;
    // Free internal heap (bytes) when the screen opened, after the buffers and tables, after the microphone driver started:
    // where the first start of the sound level meter spends internal memory. 0 = not started yet.
    uint32_t heap0 = 0, heap_bufs = 0, heap_mic = 0;
    int wait_us = 0, period_us = 0;   // per block, EMA: waiting for the microphone, and from the start of one block's work to the next
    uint32_t blocks = 0, frames = 0, late = 0;   // late: blocks that took longer than the 64 ms they last
    float band[NBANDS] = {};     // level of each band, dB (as dB(A) but not weighted; the background is taken out), 0 = nothing
};
State state();
void hold_gain(bool on);  // a measurement starts (true) or ends (false): the gain stays put in between, even if it clips
void set_gain(int db);   // -1 automatic, else the analog gain in dB (0 .. gain_max_db); changing it drops a recorded background
// The fine spectrum for the browser page: every FFT line (lines 1..H-1, 15.6 Hz apart on the stick, 31 Hz on the Cardputer) of frames
// that overlap by half (~30 a second), one byte per line = dB x 2 (0 = nothing), two frames averaged, the background taken out.
// Computed only while a page asks (fine_want() keeps it on for 2 s). fine_pending(seq) = frames the reader has not taken;
// fine() writes them oldest first as [u16 age in ms][lines bytes] each (at most 16), sets seq and h (line k lies at k*8000/h Hz).
constexpr int FINE_MAX = 511;
void fine_want();
void fine_rate(int fps);   // 10..30 frames a second asked by the page (10: one frame per block, 30: two); 10 until a page asks
int fine_lines();
int fine_pending(uint32_t seq);
int fine(uint8_t *out, uint32_t &seq, int &h, int max_frames, int lines);   // never more than max_frames; 0 if lines (what the caller sized for) is no longer the line count
// Test of the microphone with the file from the Telegram bot ("Sound level meter test"), on the test page
// only: a 2 kHz marker for 3 s, then 5 s each: quiet, white noise, 3-8 kHz noise, clicks,
// 1-4 kHz noise, the same 12 dB louder.
constexpr int TEST_CHECKS = 5;   // microphone, cavitation, bearings, impacts, level step
enum TestPhase { T_WAIT, T_RUN, T_DONE };
struct Test {
    TestPhase phase = T_WAIT;
    int segment = 0;              // 0..5 while running
    bool ok[TEST_CHECKS] = {};
    float val[TEST_CHECKS] = {};  // dB above quiet, cavitation, bearings, impacts (0..1), level step dB
    bool passed = false;
};
void test_enable(bool on);        // the test page turns waiting for the marker on and off
Test test();

// Front button: 2 s of silence, then records the background (3 s); or forgets it when one is set. Returns true when recording starts.
bool background_toggle();
void background_hold();             // the button is still down: the 2 s start at its release
}  // namespace soundmeter
