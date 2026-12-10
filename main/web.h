#pragma once
// Web panel at http://kamerton.local (or the IP on the stick's "Сеть" page; on
// the own network KAMERTON it is http://192.168.4.1):
//   /            the page with live charts (uPlot, served from flash)
//   /ws          WebSocket: waveform (binary 'W'), spectra (binary 'S'),
//                metrics (JSON) - pushed by the stick
//   /api/...     state, settings, Wi-Fi, pump profiles, CSV export, OTA, log
namespace web {
void start();
int clients();     // open WebSocket connections (shown on the stick)
}
