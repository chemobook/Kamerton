#pragma once
#include <string>
#include <cstdint>
// Web panel at http://kamerton.local (or the IP on the stick's "Сеть" page; on
// the own network KAMERTON it is http://192.168.4.1):
//   /            the page with live charts (uPlot, served from flash)
//   /ws          WebSocket: waveform (binary 'W'), spectra (binary 'S'),
//                metrics (JSON) - pushed by the stick
//   /api/...     state, settings, Wi-Fi, pump profiles, CSV export, OTA, log
namespace web {
void start();
int64_t last_request_us();   // when the last HTTP request came, of any kind (esp_timer us; 0 = none yet)
int clients();     // open WebSocket connections (shown on the stick)
// A page that is open and looking now: it asked /api/state in the last 6 s (the page asks every second while it is on screen).
// A WebSocket alone says less: a phone that went to sleep or a closed tab leaves its socket in the list until the next send fails.
bool page_open();
std::string page_addr();   // the address the open page was reached at (empty: no page open)
int64_t state_seen_us();   // when the page last asked for the state (esp_timer us; 0 = never)
bool busy();       // a firmware upload or a capture runs: the stick must not go to standby
}
