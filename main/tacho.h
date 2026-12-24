#pragma once
// IR tachometer (M5StickS3 only): the IR LED on G46 sends short 38 kHz bursts, the IR receiver on
// G42 answers while a reflective mark on the shaft passes in front of the stick. One group of
// answers = one revolution. Runs only while the tachometer screen is shown (it needs the 5 V rail).
#include <cstdint>
#include <vector>

namespace tacho {
constexpr bool AVAILABLE =
#if defined(BOARD_CARDPUTER)
    false;   // the Cardputer ADV has an IR LED but no receiver
#else
    true;
#endif
constexpr int BIN_MS = 250;                 // graph step
constexpr int BINS = 60 * 1000 / BIN_MS;    // 60 s of history (State::bins)
constexpr int HIST = 180 * 1000 / BIN_MS;   // 3 minutes (State::hist, the graph page)

void enable(bool on);                       // the screen turns it on and off
bool enabled();

struct State {
    float rpm = 0;           // now (median of the last revolutions), 0 = no steady signal (tacho_sig.h)
    bool steady = false;     // the last revolutions agree: a mark is turning
    float avg = 0;           // mean over the shown window
    float spread = 0;        // max - min of the 250 ms means in the window
    int revs = 0;            // revolutions counted since the screen was opened
    uint32_t echoes = 0;     // receiver answers in all (shows the IR path works)
    bool echo_now = false;   // an answer in the last 0.2 s
    std::vector<float> bins; // 250 ms means, oldest first, 0 = no data (the last 60 s)
    std::vector<float> hist; // the same for 3 minutes, only when asked
};
State state(bool with_hist = false);
void reset();

// Test with the bot's test disk: two marks 120 degrees apart. The passes then come at intervals
// of 1/3 and 2/3 of a revolution; the test checks the angle (that is, the timing) and that the speed
// is steady. Works on the test page only.
constexpr float TEST_ANGLE = 120.f;
constexpr int TEST_REVS = 30;
enum TestPhase { T_WAIT, T_RUN, T_DONE };
struct Test {
    TestPhase phase = T_WAIT;
    int revs = 0;            // revolutions with the pattern seen
    float angle = 0;         // measured angle between the marks, degrees
    float rpm = 0;           // mean speed
    float spread = 0;        // max-min of the revolution speeds, %
    bool angle_ok = false, steady_ok = false, passed = false;
};
void test_enable(bool on);
Test test();
}  // namespace tacho
