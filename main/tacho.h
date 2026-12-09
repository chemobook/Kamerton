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
constexpr int BINS = 60 * 1000 / BIN_MS;    // 60 s of history

void enable(bool on);                       // the screen turns it on and off
bool enabled();

struct State {
    float rpm = 0;           // now (median of the last revolutions), 0 = no mark seen for 2 s
    float avg = 0;           // mean over the shown window
    float spread = 0;        // max - min of the 250 ms means in the window
    int revs = 0;            // revolutions counted since the screen was opened
    uint32_t echoes = 0;     // receiver answers in all (shows the IR path works)
    bool echo_now = false;   // an answer in the last 0.2 s
    std::vector<float> bins; // 250 ms means, oldest first, 0 = no data
};
State state();
void reset();
}  // namespace tacho
