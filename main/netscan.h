#pragma once
// Network mode (Cardputer ADV only: what it finds goes to the microSD card).
//   Wi-Fi      every access point in range: name, BSSID, channel, signal, protection, standard.
//              Passive: the radio only listens to beacons and sends nothing.
//   Devices    the addresses in the joined network: ARP over the whole subnet (/24 at most),
//              names by mDNS and NetBIOS, the phones on the own network KAMERTON.
//   Subnets    which other private subnets answer through the gateway (a ping to their .1).
//   Link       the gateway pinged every 2 s: delay, losses, every outage with its length.
// Everything except the passive Wi-Fi scan sends packets into the network, so it starts only
// when the user asks for it: a ship's network (bridge, ECDIS, engine control) is not ours to probe.
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "board.h"

namespace netscan {
constexpr bool AVAILABLE = board::CARDPUTER;
enum Job : int { WIFI = 1, HOSTS = 2, SUBNETS = 4 };

void start();                 // the worker (Cardputer only)
// Queue a job. false: another one runs, or HOSTS / SUBNETS without a joined network.
bool request(int job);
void monitor(bool on);        // the link watch (needs a joined network)
bool monitoring();

struct Summary {
    bool busy = false;
    const char *what = "";    // the job running: "wifi", "hosts", "subnets"
    float progress = 0;       // 0..1
    bool joined = false;      // a network to scan (not only the own one)
    std::string ssid, ip, gw;
    int prefix = 0;
    int aps = -1, hosts = -1, subnets = -1;   // -1 = not looked yet
    bool mon = false;
    int sent = 0, lost = 0, rtt = -1, rtt_avg = -1, outages = 0;
    std::string file;         // the last file written to the card
};
Summary summary();
// The lists for the screen, best first: two columns per line.
std::vector<std::pair<std::string, std::string>> wifi_lines();
std::vector<std::pair<std::string, std::string>> host_lines();
// Everything as JSON for the page, written in pieces (the Cardputer has no room for it whole).
void json(const std::function<bool(const char *, size_t)> &out);
}  // namespace netscan
