#pragma once
// Network mode (Cardputer ADV only: what it finds goes to the microSD card).
//   Wi-Fi      every access point in range: name, BSSID, channel, signal, protection, standard.
//              Passive: the radio only listens to beacons and sends nothing.
//   Devices    the addresses in the joined network: ARP over the whole subnet (/24 at most),
//              names by mDNS and NetBIOS, the phones on the own network KAMERTON.
//   Subnets    which other private subnets answer through the gateway (a ping to their .1).
//   Ports      the open TCP ports of the devices found: a plain connection to each of ~1200 common
//              ones, four at a time, closed at once. The own /24 only, after a "yes" on the screen.
//   Devices are kept on the card, a list per network: a new one is marked until the user says it is
//   known, one that did not answer this time stays in the list as missing.
//   Link       the gateway pinged every 2 s: delay, losses, every outage with its length;
//              once, on request: is there a DNS and the Internet.
// Everything except the passive Wi-Fi scan sends packets into the network, so it starts only
// when the user asks for it: a ship's network (bridge, ECDIS, engine control) is not ours to probe.
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "board.h"

namespace netscan {
constexpr bool AVAILABLE = board::CARDPUTER;
enum Job : int { WIFI = 1, HOSTS = 2, SUBNETS = 4, PORTS = 8, LINK = 16 };

void start();                 // the worker (Cardputer only)
// Queue a job. false: another one runs, or an active one without a joined network.
bool request(int job);
void stop();                  // end the running job early
void monitor(bool on);        // the link watch (needs a joined network)
bool monitoring();
// A device is known from now on (empty mac: all of them); forget: drops one that is missing.
void known(const std::string &mac, bool forget);
int take_alert();             // devices first seen by the last search, once

struct Summary {
    bool busy = false;
    const char *what = "";    // the job running: "wifi", "hosts", "subnets", "ports", "link"
    float progress = 0;       // 0..1
    bool joined = false;      // a network to scan (not only the own one)
    std::string ssid, ip, gw;
    int prefix = 0;
    int aps = -1, hosts = -1, subnets = -1;   // -1 = not looked yet
    int fresh = -1;           // devices not known yet; -1 = nothing to compare with
    int gone = 0;             // known ones that did not answer
    int checked = -1, open = -1;   // ports
    int inet = -1;            // the Internet: 0 no, 1 yes, 2 a login page in between, 3 no DNS
    std::string dns;
    bool mon = false, down = false;
    int sat = -1;             // the satellite terminal: ms, -1 no answer, -2 none
    int off_s = 0, day_outs = 0;   // the last 24 h: seconds without a link, outages
    int sent = 0, lost = 0, rtt = -1, rtt_avg = -1, outages = 0;
    std::string file;         // the last file written to the card
};
Summary summary();
// The networks to choose from on the screen: strongest first, each name once, no hidden ones.
struct Choice { std::string ssid; int rssi; bool open, eap; };
std::vector<Choice> wifi_choices();
// Everything as JSON for the page, written in pieces (the Cardputer has no room for it whole).
void json(const std::function<bool(const char *, size_t)> &out);
}  // namespace netscan
