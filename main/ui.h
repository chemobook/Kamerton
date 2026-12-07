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
void page_step(int dir);
void toast(const std::string &text);
// Copy of the screen (240x135, RGB332), for /api/screen.bmp.
void snapshot(std::vector<uint8_t> &out, int &w, int &h);
// Shows screen `page` (0..3).
void show_page(int page);
}
