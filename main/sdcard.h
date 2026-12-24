#pragma once
// microSD card (Cardputer ADV): folder /sd/Vibroscope with long recordings. Optional: without a
// card everything else works, the screens just say so. Not used as RAM: far too slow for the FFT.
#include <cstdint>
#include <string>

namespace sdcard {
enum State : uint8_t { NONE = 0, OK = 1, BAD = 2, NOT_BUILT = 3 };
void start();                       // looks for a card once at boot (mounts, then lets go)
// Mounted only while in use: use() before touching /sd, release() after.
bool use();
void release();
State state();
uint32_t free_mb();
std::string status_text(bool en);   // one short line for the screen

// Long recording of the main sensor to /sd/Vibroscope/rec/<time>.csv, until stopped or the card is full.
// err is in the stick's language, or in English (en = true) for the web page, which translates it itself.
bool rec_start(std::string &err, bool en);
void rec_stop();
bool recording();
int rec_seconds();
std::string rec_file();
}  // namespace sdcard
