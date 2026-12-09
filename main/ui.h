#pragma once
// Screens on the 240x135 display (8-bit canvas, pushed when something changes):
//   Обзор   velocity RMS with the ISO zone, peak line, kurtosis, HF energy
//   Спектр  velocity spectrum of the headline axis
//   Сигнал  live waveform of the three axes
//   Сеть    address for the phone, Wi-Fi, clients, version
#include <cstdint>
#include <string>
#include <vector>

namespace ui {
void start();
// Full-screen battery message (boot check, shutdown); the normal screens stop.
void power_screen(const std::string &title, const std::string &line1, const std::string &line2, int level,
                  uint8_t brightness);
void page_step(int dir);
void toast(const std::string &text);
// Copy of the screen (240x135, RGB332), for /api/screen.bmp.
void snapshot(std::vector<uint8_t> &out, int &w, int &h);
// Shows screen `page`: 0 overview, 1 spectrum, 2 waveform, 3 network, 4 Telegram, 5 IR tachometer (stick).
void show_page(int page);
int page();
// Keyboard text entry (Cardputer): a title, the value typed so far, a hint; until entry_end().
void entry(const std::string &title, const std::string &value, const std::string &hint);
void entry_end();
}
