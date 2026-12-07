#pragma once
// Wi-Fi (taken from Anna 2): up to 10 known networks, connects to the strongest
// one in range and moves to the next on loss. With no known network nearby for
// 20 s (or an empty list) it also opens its own network SETUP_AP_SSID with the
// panel at http://192.168.4.1 (password optional, see settings). Time via SNTP,
// name via mDNS (http://vibro.local).
#include <cstdint>
#include <string>

namespace net {
void start();
void reload();               // Wi-Fi list changed in the web panel
bool connected();
bool ap_active();
std::string ip();
std::string ssid();
int rssi();                  // dBm, 0 when offline
int bars();                  // 0..3 for the status bar
std::string scan_json();     // [{"ssid":..,"rssi":..,"open":..}] for the web panel
uint32_t revision();
}
