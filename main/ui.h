#pragma once
// Screens on the 240x135 display (8-bit canvas, pushed when something changes):
//   Обзор   velocity RMS with the ISO zone, peak line, kurtosis, HF energy
//   Спектр  velocity spectrum of the headline axis
//   Сигнал  live waveform of the three axes
//   Сеть    address for the phone, Wi-Fi, clients, version
#include <string>

namespace ui {
void start();
void page_step(int dir);
void toast(const std::string &text);
}
