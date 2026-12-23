#pragma once
// Wi-Fi: the own network SETUP_AP_SSID with the panel at http://192.168.4.1 is
// always on (password optional, see settings). Optionally it also joins the
// strongest known network in range (up to 10) and moves to the next on loss. Time via SNTP,
// name via mDNS (http://kamerton.local).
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
// Join this network now (chosen on the Cardputer's screen). The own network stays on. The password
// is saved only when it has worked; otherwise the device goes back to the networks it knows.
enum class Join { NONE, TRYING, OK, BAD_PASS, NOT_FOUND, FAILED };
void join(const std::string &ssid, const std::string &pass);
Join join_state();
// Deep standby: the radio is switched off completely (true) and comes back by itself (false): the own network,
// the known networks, mDNS. false = not now (a scan is running), try again.
bool sleep(bool on);
bool asleep();
int ap_stations();           // phones on the own network now
}
