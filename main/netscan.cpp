#include "netscan.h"

#include "oui.h"

#include "config.h"

#include <esp_log.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <new>

#if defined(BOARD_CARDPUTER)
#include <esp_netif_net_stack.h>
#include <fcntl.h>
#include <lwip/etharp.h>
#include <lwip/inet.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <lwip/tcpip.h>
#include <mdns.h>
#include <sys/stat.h>
#include "sdcard.h"
#include "settings.h"
#endif

namespace netscan {
namespace {
#if defined(BOARD_CARDPUTER)
const char *TAG = "netscan";
#endif

struct Ap {
    char ssid[33];
    uint8_t bssid[6];
    uint8_t ch;
    int8_t rssi;
    uint8_t auth;
    char phy[8];
};
enum Src : uint8_t { S_ARP = 1, S_MDNS = 2, S_NBNS = 4, S_AP = 8, S_GW = 16, S_SELF = 32, S_NEW = 64, S_GONE = 128 };
struct Host {
    uint32_t ip = 0;          // network order
    uint8_t mac[6] = {};
    bool has_mac = false;
    char name[28] = "";
    char svc[20] = "";
    uint8_t src = 0;
};
struct Subnet { uint32_t gw; int16_t rtt; };
struct Open { uint32_t ip; uint16_t port; };
struct Outage { time_t start; int64_t start_us; int seconds; uint8_t kind; };   // kind: 0 gateway, 1 Internet
struct Day { uint16_t seen = 0, off = 0; uint32_t sum = 0, n = 0; };      // seconds watched, without a link; ping

std::mutex s_mu;
std::vector<Ap> s_aps;
std::vector<Host> s_hosts;
std::vector<Subnet> s_subnets;
std::vector<Open> s_open;
int s_fresh = -1, s_checked = -1, s_inet = -1;
time_t s_open_t = 0;
std::string s_dns;
bool s_aps_done = false, s_hosts_done = false, s_sub_done = false;
time_t s_aps_t = 0, s_hosts_t = 0, s_sub_t = 0;
std::string s_range, s_file;
// link watch
constexpr int HIST = 90;
int16_t s_hist[HIST];
int s_hist_n = 0, s_hist_at = 0;
int s_sent = 0, s_lost = 0, s_rtt = -1;
#if defined(BOARD_CARDPUTER)
int s_run_lost = 0;
#endif
std::vector<Outage> s_out;
constexpr int DAY = 288;
[[maybe_unused]] uint32_t s_day_at = 0;
bool s_down = false;
[[maybe_unused]] bool s_inet_seen = false;
int s_sat = -2;
std::atomic<bool> s_fresh_watch{false}, s_save{false};
std::atomic<int> s_alert{0};
#if defined(BOARD_CARDPUTER)
Day s_day[DAY];
#endif

std::atomic<int> s_req{0};
std::atomic<bool> s_busy{false}, s_mon{false}, s_stop{false};
std::atomic<const char *> s_what{""};
std::atomic<float> s_prog{0};

const char *auth_name(uint8_t a) {
    switch (a) {
    case WIFI_AUTH_OPEN: return "open";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA";
    case WIFI_AUTH_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-EAP";
    case WIFI_AUTH_WPA3_PSK: return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
    case WIFI_AUTH_OWE: return "OWE";
    default: return "?";
    }
}

std::string ip_str(uint32_t ip_n) {
    const uint8_t *b = reinterpret_cast<const uint8_t *>(&ip_n);
    char t[16];
    snprintf(t, sizeof t, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    return t;
}
#if defined(BOARD_CARDPUTER)
extern "C" const uint8_t oui_start[] asm("_binary_oui_bin_start"), oui_end[] asm("_binary_oui_bin_end");
std::string maker(const Host &h) { return h.has_mac ? oui::maker(oui_start, size_t(oui_end - oui_start), h.mac) : ""; }
#else
std::string maker(const Host &) { return ""; }
#endif
std::string mac_str(const uint8_t *m) {
    char t[18];
    snprintf(t, sizeof t, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    return t;
}
std::string when(time_t t) {
    if (t < 1600000000) return "";
    struct tm tm;
    localtime_r(&t, &tm);
    char b[24];
    strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &tm);
    return b;
}
// JSON string body: quotes, backslashes and control characters escaped.
std::string jstr(const char *s) {
    std::string o = "\"";
    for (; *s; ++s) {
        unsigned char c = *s;
        if (c == '"' || c == '\\') o += '\\', o += char(c);
        else if (c < 0x20) { char e[8]; snprintf(e, sizeof e, "\\u%04x", c); o += e; }
        else o += char(c);
    }
    return o + "\"";
}

#if defined(BOARD_CARDPUTER)
esp_netif_t *sta() { return esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"); }
esp_netif_t *apif() { return esp_netif_get_handle_from_ifkey("WIFI_AP_DEF"); }
bool joined(esp_netif_ip_info_t &info) {
    esp_netif_t *n = sta();
    return n && esp_netif_get_ip_info(n, &info) == ESP_OK && info.ip.addr != 0;
}
int prefix_of(uint32_t mask_n) { return __builtin_popcount(mask_n); }

// ---------- the card ----------
void card_write(const char *kind, const std::string &text, bool append) {
    if (!sdcard::use()) return;
    mkdir("/sd/Vibroscope", 0775);
    mkdir("/sd/Vibroscope/net", 0775);
    char path[64];
    time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    if (append) snprintf(path, sizeof path, "/sd/Vibroscope/net/%s.csv", kind);
    else if (now > 1600000000) {
        char d[20];
        strftime(d, sizeof d, "%Y%m%d-%H%M%S", &tm);
        snprintf(path, sizeof path, "/sd/Vibroscope/net/%s-%s.csv", kind, d);
    } else {
        snprintf(path, sizeof path, "/sd/Vibroscope/net/%s-up%lld.csv", kind, (long long)(esp_timer_get_time() / 1000000));
    }
    FILE *f = fopen(path, append ? "a" : "w");
    if (f) {
        fwrite(text.data(), 1, text.size(), f);
        fclose(f);
        std::lock_guard<std::mutex> l(s_mu);
        s_file = path + 3;   // without "/sd"
    } else {
        ESP_LOGW(TAG, "cannot write %s", path);
    }
    sdcard::release();
}
std::string csv_q(const char *s) {
    std::string o = "\"";
    for (; *s; ++s) o += *s == '"' ? std::string("\"\"") : std::string(1, *s);
    return o + "\"";
}

// ---------- Wi-Fi ----------
void do_wifi() {
    std::vector<wifi_ap_record_t> rec;
    for (int tries = 0; tries < 5; ++tries) {   // the connection manager may be scanning just now
        wifi_scan_config_t sc = {};
        sc.show_hidden = true;
        sc.scan_type = WIFI_SCAN_TYPE_PASSIVE;
        sc.scan_time.passive = 120;
        if (esp_wifi_scan_start(&sc, true) == ESP_OK) {
            uint16_t n = 0;
            esp_wifi_scan_get_ap_num(&n);
            n = std::min<uint16_t>(n, 48);
            rec.resize(n);
            if (!n || esp_wifi_scan_get_ap_records(&n, rec.data()) != ESP_OK) {
                esp_wifi_clear_ap_list();
                n = 0;
            }
            rec.resize(n);
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
    std::vector<Ap> aps;
    for (auto &r : rec) {
        Ap a = {};
        memcpy(a.ssid, r.ssid, 32);
        a.ssid[32] = 0;
        memcpy(a.bssid, r.bssid, 6);
        a.ch = r.primary;
        a.rssi = r.rssi;
        a.auth = r.authmode;
        snprintf(a.phy, sizeof a.phy, "%s%s%s%s", r.phy_11b ? "b" : "", r.phy_11g ? "g" : "", r.phy_11n ? "n" : "", r.phy_11ax ? "ax" : "");
        aps.push_back(a);
    }
    std::sort(aps.begin(), aps.end(), [](const Ap &x, const Ap &y) { return x.rssi > y.rssi; });
    std::string csv = "ssid,bssid,channel,rssi_dbm,security,standard\n";
    for (auto &a : aps) {
        char l[80];
        snprintf(l, sizeof l, ",%s,%u,%d,%s,802.11%s\n", mac_str(a.bssid).c_str(), a.ch, a.rssi, auth_name(a.auth), a.phy);
        csv += csv_q(a.ssid) + l;
    }
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_aps = std::move(aps);
        s_aps_done = true;
        s_aps_t = time(nullptr);
    }
    card_write("wifi", csv, false);
}

// ---------- devices ----------
struct ArpCtx {
    struct netif *nif;
    uint32_t ip[6];
    uint8_t mac[6][6];
    bool found[6];
    int n;
    bool ask;
    SemaphoreHandle_t done;
};
void arp_cb(void *p) {   // in the TCP/IP task: the ARP table belongs to it
    ArpCtx *c = static_cast<ArpCtx *>(p);
    for (int i = 0; i < c->n; ++i) {
        ip4_addr_t a;
        a.addr = c->ip[i];
        if (c->ask) {
            etharp_request(c->nif, &a);
        } else {
            struct eth_addr *eth = nullptr;
            const ip4_addr_t *got = nullptr;
            if (etharp_find_addr(c->nif, &a, &eth, &got) >= 0 && eth) {
                memcpy(c->mac[i], eth->addr, 6);
                c->found[i] = true;
            }
        }
    }
    xSemaphoreGive(c->done);
}
bool in_tcpip(ArpCtx &c) {
    if (tcpip_callback(arp_cb, &c) != ERR_OK) return false;
    xSemaphoreTake(c.done, portMAX_DELAY);
    return true;
}

Host *find(std::vector<Host> &v, uint32_t ip) {
    for (auto &h : v) if (h.ip == ip) return &h;
    return nullptr;
}
Host &add(std::vector<Host> &v, uint32_t ip) {
    if (Host *h = find(v, ip)) return *h;
    v.push_back(Host());
    v.back().ip = ip;
    return v.back();
}
void put_name(Host &h, const char *n) {
    if (!h.name[0] && n && *n) snprintf(h.name, sizeof h.name, "%s", n);
}

// NetBIOS node status ("*"): Windows machines, NAS and many printers answer with their name.
void nbns(std::vector<Host> &hosts) {
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) return;
    timeval tv = {0, 200000};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    uint8_t q[50] = {0x4B, 0x4D, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0x20, 'C', 'K'};
    for (int i = 15; i < 45; ++i) q[i] = 'A';
    q[45] = 0, q[46] = 0, q[47] = 0x21, q[48] = 0, q[49] = 1;
    int asked = 0;
    for (auto &h : hosts) {
        if (h.name[0] || (h.src & S_SELF)) continue;
        sockaddr_in to = {};
        to.sin_family = AF_INET;
        to.sin_port = htons(137);
        to.sin_addr.s_addr = h.ip;
        sendto(s, q, sizeof q, 0, reinterpret_cast<sockaddr *>(&to), sizeof to);
        ++asked;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    int64_t end = esp_timer_get_time() + (asked ? 1500000 : 0);
    uint8_t b[600];
    while (esp_timer_get_time() < end) {
        sockaddr_in from = {};
        socklen_t fl = sizeof from;
        int n = recvfrom(s, b, sizeof b, 0, reinterpret_cast<sockaddr *>(&from), &fl);
        if (n < 57 + 18 || b[0] != 0x4B || b[1] != 0x4D) continue;
        int names = b[56];
        Host *h = find(hosts, from.sin_addr.s_addr);
        if (!h) continue;
        for (int i = 0; i < names && 57 + (i + 1) * 18 <= n; ++i) {
            const uint8_t *e = b + 57 + i * 18;
            if (e[15] != 0x00 || (e[16] & 0x80)) continue;   // the workstation name, not a group
            char nm[16];
            memcpy(nm, e, 15);
            nm[15] = 0;
            for (int k = 14; k >= 0 && nm[k] == ' '; --k) nm[k] = 0;
            put_name(*h, nm);
            h->src |= S_NBNS;
            break;
        }
    }
    close(s);
}

void mdns_names(std::vector<Host> &hosts) {
    static const char *const SVC[] = {"_http", "_workstation", "_ssh", "_smb", "_ipp", "_printer", "_device-info",
                                      "_googlecast", "_airplay", "_hap", "_rtsp", "_esphomelib"};
    int i = 0;
    for (const char *svc : SVC) {
        if (s_stop) break;
        s_prog = 0.75f + 0.2f * float(i++) / (sizeof SVC / sizeof *SVC);
        mdns_result_t *res = nullptr;
        if (mdns_query_ptr(svc, "_tcp", 1200, 16, &res) != ESP_OK) continue;
        for (mdns_result_t *r = res; r; r = r->next)
            for (mdns_ip_addr_t *a = r->addr; a; a = a->next) {
                if (a->addr.type != ESP_IPADDR_TYPE_V4) continue;
                if (hosts.size() >= 160 && !find(hosts, a->addr.u_addr.ip4.addr)) continue;
                Host &h = add(hosts, a->addr.u_addr.ip4.addr);
                h.src |= S_MDNS;
                put_name(h, r->hostname ? r->hostname : r->instance_name);
                if (strlen(h.svc) + strlen(svc) + 1 < sizeof h.svc && !strstr(h.svc, svc + 1)) {
                    if (h.svc[0]) strcat(h.svc, ",");
                    strcat(h.svc, svc + 1);
                }
            }
        mdns_query_results_free(res);
    }
}

// ---------- the list of known devices: a file per network ----------
std::string known_path() {
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return "";
    uint32_t h = 2166136261u;
    for (const uint8_t *p = ap.ssid; *p && p < ap.ssid + sizeof ap.ssid; ++p) h = (h ^ *p) * 16777619u;
    char path[56];
    snprintf(path, sizeof path, "/sd/Vibroscope/net/known-%08lx.txt", (unsigned long)h);
    return path;
}
bool listed(const Host &h) { return h.has_mac && !(h.src & (S_SELF | S_AP)); }
void known_save() {
    std::string path = known_path(), t;
    {
        std::lock_guard<std::mutex> l(s_mu);
        if (!s_hosts_done) return;
        for (auto &h : s_hosts)
            if (listed(h)) t += mac_str(h.mac) + (h.src & S_NEW ? ",N," : ",K,") + ip_str(h.ip) + "," + h.name + "\n";
    }
    if (path.empty() || !sdcard::use()) return;
    mkdir("/sd/Vibroscope", 0775);
    mkdir("/sd/Vibroscope/net", 0775);
    if (FILE *f = fopen(path.c_str(), "w")) {
        fwrite(t.data(), 1, t.size(), f);
        fclose(f);
    }
    sdcard::release();
}
std::vector<Host> known_load() {
    std::vector<Host> v;
    std::string path = known_path();
    if (!path.empty() && sdcard::use()) {
        if (FILE *f = fopen(path.c_str(), "r")) {
            char line[80];
            while (v.size() < 200 && fgets(line, sizeof line, f)) {
                unsigned m[6];
                char flag, ip[16], name[28] = "";
                if (sscanf(line, "%x:%x:%x:%x:%x:%x,%c,%15[^,],%27[^\r\n]", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5], &flag, ip, name) < 8) continue;
                Host h;
                for (int i = 0; i < 6; ++i) h.mac[i] = uint8_t(m[i]);
                h.has_mac = true;
                h.ip = inet_addr(ip);
                strcpy(h.name, name);
                if (flag == 'N') h.src = S_NEW;
                v.push_back(h);
            }
            fclose(f);
        }
        sdcard::release();
    }
    if (v.empty()) {                     // no card: against the previous search
        std::lock_guard<std::mutex> l(s_mu);
        for (auto &h : s_hosts) if (listed(h)) { v.push_back(h); v.back().src &= S_NEW; }
    }
    return v;
}
// Marks the new devices and adds the missing ones; how many are first seen now, -1 = nothing to compare with.
int compare(std::vector<Host> &hosts) {
    auto old = known_load();
    if (old.empty()) return -1;
    int first = 0;
    for (auto &h : hosts) {
        if (!listed(h)) continue;
        auto it = std::find_if(old.begin(), old.end(), [&](const Host &o) { return !memcmp(o.mac, h.mac, 6); });
        if (it == old.end()) { h.src |= S_NEW; ++first; continue; }
        h.src |= it->src & S_NEW;
        put_name(h, it->name);
        old.erase(it);
    }
    for (auto &o : old) {
        if (hosts.size() >= 200) break;
        o.src = (o.src & S_NEW) | S_GONE;
        hosts.push_back(o);
    }
    return first;
}

void do_hosts() {
    std::vector<Host> hosts;
    esp_netif_ip_info_t info;
    // The phones and computers on the own network KAMERTON.
    wifi_sta_list_t sl = {};
    esp_netif_t *ap = apif();
    if (ap && esp_wifi_ap_get_sta_list(&sl) == ESP_OK && sl.num > 0) {
        esp_netif_pair_mac_ip_t pairs[10] = {};
        int n = std::min(sl.num, 10);
        for (int i = 0; i < n; ++i) memcpy(pairs[i].mac, sl.sta[i].mac, 6);
        esp_netif_dhcps_get_clients_by_mac(ap, n, pairs);
        for (int i = 0; i < n; ++i) {
            if (!pairs[i].ip.addr) continue;
            Host &h = add(hosts, pairs[i].ip.addr);
            memcpy(h.mac, pairs[i].mac, 6);
            h.has_mac = true;
            h.src |= S_AP;
        }
    }
    std::string range;
    if (joined(info)) {
        struct netif *nif = static_cast<struct netif *>(esp_netif_get_netif_impl(sta()));
        uint32_t ip = ntohl(info.ip.addr), mask = ntohl(info.netmask.addr);
        if (prefix_of(info.netmask.addr) < 24) mask = 0xFFFFFF00u;   // wider nets: the own /24 only
        uint32_t base = ip & mask, last = base | ~mask;
        range = ip_str(htonl(base)) + "/" + std::to_string(prefix_of(htonl(mask)));
        Host &self = add(hosts, info.ip.addr);
        self.src |= S_SELF;
        esp_read_mac(self.mac, ESP_MAC_WIFI_STA);
        self.has_mac = true;
        add(hosts, info.gw.addr).src |= S_GW;
        ArpCtx c = {};
        c.nif = nif;
        c.done = xSemaphoreCreateBinary();
        for (uint32_t a = base + 1; a < last && c.done && nif && !s_stop; a += 6) {
            s_prog = 0.7f * float(a - base) / float(last - base);
            c.n = 0;
            for (uint32_t b = a; b < a + 6 && b < last; ++b) c.ip[c.n++] = htonl(b);
            memset(c.found, 0, sizeof c.found);
            c.ask = true;
            if (!in_tcpip(c)) break;
            vTaskDelay(pdMS_TO_TICKS(250));
            c.ask = false;
            if (!in_tcpip(c)) break;
            for (int i = 0; i < c.n; ++i) {
                if (!c.found[i] || hosts.size() >= 160) continue;
                Host &h = add(hosts, c.ip[i]);
                memcpy(h.mac, c.mac[i], 6);
                h.has_mac = true;
                h.src |= S_ARP;
            }
        }
        if (c.done) vSemaphoreDelete(c.done);
        // the gateway answered no ARP: it is still there (it gave us the address)
    }
    s_prog = 0.72f;
    nbns(hosts);
    mdns_names(hosts);
    std::sort(hosts.begin(), hosts.end(), [](const Host &x, const Host &y) { return ntohl(x.ip) < ntohl(y.ip); });
    bool full = joined(info) && !s_stop;
    int first = full ? compare(hosts) : -1;
    std::string csv = "ip,mac,maker,name,services,found_by\n";
    for (auto &h : hosts) {
        std::string by;
        if (h.src & S_SELF) by += "this device ";
        if (h.src & S_GW) by += "gateway ";
        if (h.src & S_AP) by += "KAMERTON ";
        if (h.src & S_ARP) by += "arp ";
        if (h.src & S_MDNS) by += "mdns ";
        if (h.src & S_NBNS) by += "netbios ";
        if (h.src & S_NEW) by += "new ";
        if (h.src & S_GONE) by += "no answer ";
        csv += ip_str(h.ip) + "," + (h.has_mac ? mac_str(h.mac) : "") + "," + csv_q(maker(h).c_str()) + "," + csv_q(h.name) + "," + csv_q(h.svc) + "," + by + "\n";
    }
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_hosts = std::move(hosts);
        s_hosts_done = true;
        s_fresh = first < 0 ? -1 : 0;   // counted from the list
        s_hosts_t = time(nullptr);
        s_range = range;
    }
    card_write("devices", csv, false);
    if (full) known_save();
    if (first > 0) s_alert = first;
}

// ---------- ping ----------
uint16_t cksum(const uint8_t *p, int n) {
    uint32_t s = 0;
    for (int i = 0; i + 1 < n; i += 2) s += (p[i] << 8) | p[i + 1];
    if (n & 1) s += p[n - 1] << 8;
    while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
    return uint16_t(~s);
}
// Round trip in ms, -1 = no answer.
int ping_ms(uint32_t ip_n, int timeout_ms) {
    static uint16_t seq = 0;
    int s = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (s < 0) return -1;
    timeval tv = {0, 100000};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    uint8_t pkt[24] = {8, 0, 0, 0, 0x4B, 0x4D};
    ++seq;
    pkt[6] = uint8_t(seq >> 8), pkt[7] = uint8_t(seq);
    for (int i = 8; i < 24; ++i) pkt[i] = uint8_t(i);
    uint16_t c = cksum(pkt, sizeof pkt);
    pkt[2] = uint8_t(c >> 8), pkt[3] = uint8_t(c);
    sockaddr_in to = {};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = ip_n;
    int64_t t0 = esp_timer_get_time(), end = t0 + int64_t(timeout_ms) * 1000;
    int rtt = -1;
    if (sendto(s, pkt, sizeof pkt, 0, reinterpret_cast<sockaddr *>(&to), sizeof to) > 0) {
        uint8_t b[96];
        while (esp_timer_get_time() < end) {
            sockaddr_in from = {};
            socklen_t fl = sizeof from;
            int n = recvfrom(s, b, sizeof b, 0, reinterpret_cast<sockaddr *>(&from), &fl);
            if (n <= 0) continue;
            int ihl = (b[0] & 0x0F) * 4;
            if (n >= ihl + 8 && b[ihl] == 0 && b[ihl + 4] == 0x4B && b[ihl + 5] == 0x4D && b[ihl + 6] == pkt[6] &&
                b[ihl + 7] == pkt[7] && from.sin_addr.s_addr == ip_n) {
                rtt = int((esp_timer_get_time() - t0 + 999) / 1000);
                break;
            }
        }
    }
    close(s);
    return rtt;
}

void do_subnets() {
    esp_netif_ip_info_t info;
    if (!joined(info)) return;
    uint32_t ip = ntohl(info.ip.addr), mask = ntohl(info.netmask.addr);
    std::vector<uint32_t> cand;   // host order
    uint32_t c3 = (ip >> 8) & 0xFF, ab = ip & 0xFFFF0000u;
    for (int d = -4; d <= 4; ++d)
        if (d && int(c3) + d >= 0 && int(c3) + d <= 255) cand.push_back(ab | (uint32_t(int(c3) + d) << 8) | 1);
    static const uint32_t COMMON[] = {0xC0A80001, 0xC0A80101, 0xC0A80201, 0xC0A80A01, 0xC0A81401, 0xC0A85801, 0xC0A86401,
                                      0xC0A8C801, 0x0A000001, 0x0A000101, 0x0A010101, 0x0A0A0A01, 0xAC100001, 0xAC100101, 0xAC1F0001};
    for (uint32_t x : COMMON) cand.push_back(x);
    std::vector<Subnet> found;
    std::vector<uint32_t> done;
    int i = 0;
    for (uint32_t g : cand) {
        if (s_stop) break;
        s_prog = float(i++) / cand.size();
        if ((g & mask) == (ip & mask) || std::find(done.begin(), done.end(), g) != done.end()) continue;
        done.push_back(g);
        int r = ping_ms(htonl(g), 400);
        if (r >= 0) found.push_back({htonl(g), int16_t(r)});
    }
    std::string csv = "gateway_of_subnet,ping_ms\n";
    for (auto &s : found) csv += ip_str(s.gw) + "," + std::to_string(s.rtt) + "\n";
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_subnets = std::move(found);
        s_sub_done = true;
        s_sub_t = time(nullptr);
    }
    card_write("subnets", csv, false);
}

// ---------- open ports ----------
// The common ones first: a silent device (a firewall) gets only these.
constexpr uint16_t POPULAR[] = {
    80, 443, 22, 23, 21, 445, 139, 3389, 8080, 53, 25, 110, 143, 993, 995, 587, 111, 135, 515, 631, 9100, 554, 8000, 8443,
    8888, 5900, 1433, 3306, 5432, 1723, 502, 102, 20000, 44818, 2404, 47808, 1883, 8883, 5060, 5000, 5001, 7547, 8008, 8009,
    8081, 8291, 8728, 9000, 9090, 10000, 10110, 2000, 2222, 2049, 3000, 548, 88, 389, 636, 62078, 32400, 37777, 34567, 5357};
constexpr uint16_t MORE[] = {
    1080, 1194, 1234, 1352, 1434, 1494, 1521, 1701, 1720, 1755, 1812, 1863, 1880, 1900, 1935, 1962, 2082, 2083, 2086, 2087,
    2095, 2096, 2181, 2375, 2376, 2379, 2525, 2601, 3001, 3128, 3260, 3268, 3283, 3299, 3478, 3500, 3632, 3690, 3702, 4000,
    4001, 4040, 4070, 4369, 4443, 4444, 4500, 4567, 4662, 4711, 4786, 4840, 4848, 4899, 4911, 5002, 5003, 5004, 5005, 5006,
    5007, 5009, 5038, 5050, 5051, 5061, 5094, 5101, 5190, 5222, 5269, 5351, 5353, 5431, 5500, 5555, 5560, 5601, 5631, 5632,
    5666, 5672, 5683, 5800, 5801, 5901, 5902, 5938, 5984, 5985, 5986, 6000, 6001, 6379, 6443, 6666, 6667, 6668, 6881, 7000,
    7001, 7002, 7070, 7100, 7443, 7474, 7676, 7777, 7780, 8001, 8002, 8010, 8020, 8042, 8060, 8069, 8082, 8083, 8084, 8085,
    8086, 8088, 8089, 8090, 8096, 8123, 8181, 8200, 8222, 8333, 8383, 8400, 8500, 8554, 8600, 8686, 8787, 8800, 8880, 8889,
    8899, 9001, 9002, 9009, 9042, 9080, 9091, 9093, 9160, 9200, 9300, 9443, 9500, 9600, 9981, 9999, 10001, 10050, 10051,
    10243, 10443, 11000, 11211, 11434, 12000, 12345, 13579, 15000, 15672, 16992, 16993, 17500, 18080, 19999, 22222, 25565,
    27017, 28017, 30000, 32764, 32768, 37215, 49152, 49153, 49154, 49155, 50000, 50070, 51413, 52869, 60000, 61613, 64738};
constexpr int NPOP = sizeof POPULAR / sizeof *POPULAR;
constexpr size_t MAX_OPEN = 400;

void set_open(uint32_t ip, uint16_t port) {
    std::lock_guard<std::mutex> l(s_mu);
    if (s_open.size() < MAX_OPEN) s_open.push_back({ip, port});
}

// Tries the ports of one device, `SLOTS` at a time; `at`..`at`+`span` is its share of the progress bar.
void host_ports(uint32_t ip, const std::vector<uint16_t> &ports, float at, float span) {
    constexpr int SLOTS = 4;
    struct Slot { int fd = -1; uint16_t port; int64_t t0; } slot[SLOTS];
    size_t next = 0, limit = ports.size();
    int answers = 0, tried = 0, stuck = 0;
    while (!s_stop) {
        int active = 0, top = -1;
        fd_set wr;
        FD_ZERO(&wr);
        for (auto &s : slot) {
            if (s.fd < 0 && next < limit) {
                int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                if (fd >= 0) {
                    stuck = 0;
                    linger lg = {1, 0};   // close at once, leave nothing waiting on either side
                    setsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, sizeof lg);
                    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
                    sockaddr_in to = {};
                    to.sin_family = AF_INET;
                    to.sin_port = htons(ports[next]);
                    to.sin_addr.s_addr = ip;
                    s.port = ports[next++];
                    int rc = connect(fd, reinterpret_cast<sockaddr *>(&to), sizeof to);
                    if (rc == 0 || errno != EINPROGRESS) {
                        if (rc == 0) { set_open(ip, s.port); ++answers; }
                        close(fd);
                        ++tried;
                        std::lock_guard<std::mutex> l(s_mu);
                        ++s_checked;
                    } else {
                        s.fd = fd;
                        s.t0 = esp_timer_get_time();
                    }
                }
            }
            if (s.fd >= 0) { FD_SET(s.fd, &wr); top = std::max(top, s.fd); ++active; }
        }
        if (!active) {
            if (next >= limit) break;
            if (++stuck > 100) break;           // the web pages hold every socket
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        timeval tv = {0, 100000};
        int got = select(top + 1, nullptr, &wr, nullptr, &tv);
        int64_t now = esp_timer_get_time();
        for (auto &s : slot) {
            if (s.fd < 0) continue;
            if (got > 0 && FD_ISSET(s.fd, &wr)) {
                int err = 0;
                socklen_t el = sizeof err;
                getsockopt(s.fd, SOL_SOCKET, SO_ERROR, &err, &el);
                if (!err) set_open(ip, s.port);
                ++answers;                     // open, or refused: the device is talking
            } else if (now - s.t0 < 600000) {
                continue;
            }
            close(s.fd);
            s.fd = -1;
            ++tried;
            std::lock_guard<std::mutex> l(s_mu);
            ++s_checked;
        }
        if (!answers && tried >= 32) limit = std::min<size_t>(limit, NPOP);
        s_prog = at + span * float(next) / float(ports.size());
        vTaskDelay(1);
    }
    for (auto &s : slot) if (s.fd >= 0) close(s.fd);
}

void do_ports() {
    esp_netif_ip_info_t info;
    if (!joined(info)) return;
    uint32_t mask = info.netmask.addr, own = info.ip.addr;
    bool have;
    {
        std::lock_guard<std::mutex> l(s_mu);
        have = s_hosts_done;
    }
    if (!have) { s_what = "hosts"; do_hosts(); s_what = "ports"; }
    std::vector<uint32_t> ips;
    {
        std::lock_guard<std::mutex> l(s_mu);
        for (auto &h : s_hosts)
            if (!(h.src & (S_SELF | S_AP | S_GONE)) && (h.ip & mask) == (own & mask)) ips.push_back(h.ip);
        s_open.clear();
        s_checked = 0;
        s_open_t = time(nullptr);
    }
    std::vector<uint16_t> ports(POPULAR, POPULAR + NPOP);
    ports.reserve(NPOP + 1024 + sizeof MORE / sizeof *MORE);
    for (int p = 1; p <= 1024; ++p)
        if (std::find(POPULAR, POPULAR + NPOP, p) == POPULAR + NPOP) ports.push_back(uint16_t(p));
    ports.insert(ports.end(), MORE, MORE + sizeof MORE / sizeof *MORE);
    esp_wifi_set_ps(WIFI_PS_NONE);       // answers at once, not at the next beacon
    for (size_t i = 0; i < ips.size() && !s_stop && joined(info); ++i)
        host_ports(ips[i], ports, float(i) / ips.size(), 1.0f / ips.size());
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    std::string csv = "ip,open_tcp_port\n";
    {
        std::lock_guard<std::mutex> l(s_mu);
        for (auto &o : s_open) csv += ip_str(o.ip) + "," + std::to_string(o.port) + "\n";
    }
    card_write("ports", csv, false);
}

// ---------- is there the Internet ----------
// The page phones themselves ask for this: answers 204 with nothing in it; anything else is a login page.
int internet() {
    static const char HOST[] = "connectivitycheck.gstatic.com";
    addrinfo hints = {}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(HOST, "80", &hints, &res) != 0 || !res) return 3;
    int out = 0, s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s >= 0) {
        fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
        connect(s, res->ai_addr, res->ai_addrlen);
        fd_set f;
        FD_ZERO(&f);
        FD_SET(s, &f);
        timeval tv = {4, 0};
        int err = 1;
        socklen_t el = sizeof err;
        if (select(s + 1, nullptr, &f, nullptr, &tv) > 0 && getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &el) == 0 && !err) {
            char b[96];
            int n = snprintf(b, sizeof b, "GET /generate_204 HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", HOST);
            send(s, b, n, 0);
            FD_ZERO(&f);
            FD_SET(s, &f);
            tv = {4, 0};
            if (select(s + 1, &f, nullptr, nullptr, &tv) > 0 && (n = recv(s, b, sizeof b - 1, 0)) > 12) {
                b[n] = 0;
                if (!strncmp(b, "HTTP/", 5)) out = !strncmp(b + 9, "204", 3) ? 1 : 2;
            }
        }
        close(s);
    }
    freeaddrinfo(res);
    return out;
}

void do_link() {
    esp_netif_ip_info_t info;
    if (!joined(info)) return;
    esp_netif_dns_info_t d = {};
    std::string dns;
    if (esp_netif_get_dns_info(sta(), ESP_NETIF_DNS_MAIN, &d) == ESP_OK && d.ip.u_addr.ip4.addr) dns = ip_str(d.ip.u_addr.ip4.addr);
    int r = -1;
    for (int i = 0; i < 3 && r < 0; ++i) r = ping_ms(info.gw.addr, 1000);
    s_prog = 0.4f;
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_dns = dns;
        if (!s_mon) s_rtt = r;
    }
    int in = internet();
    std::lock_guard<std::mutex> l(s_mu);
    s_inet = in;
}

// Another network: what was found in the previous one is not about it.
void forget() {
    std::lock_guard<std::mutex> l(s_mu);
    s_hosts.clear(), s_subnets.clear(), s_open.clear();
    s_hosts_done = s_sub_done = false;
    s_fresh = s_checked = s_inet = -1;
    s_dns.clear();
    s_rtt = -1;
}

// The last 24 hours in pieces of 5 minutes.
void day_step() {
    uint32_t at = uint32_t(esp_timer_get_time() / 300000000);
    if (at == s_day_at) return;
    std::string line;
    {
        std::lock_guard<std::mutex> l(s_mu);
        const Day &d = s_day[s_day_at % DAY];
        if (d.seen && time(nullptr) > 1600000000)
            line = when(time(nullptr)) + "," + std::to_string(d.n ? int(d.sum / d.n) : -1) + "," + std::to_string(s_sat) + "," + std::to_string(s_inet) + "," + std::to_string(d.off) + "\n";
        for (uint32_t i = s_day_at + 1; i <= at && i <= s_day_at + DAY; ++i) s_day[i % DAY] = Day();
        s_day_at = at;
    }
    if (!line.empty()) card_write("delay", line, true);   // time, gateway ms, satellite ms, Internet, seconds without a link
}

void watch_once() {
    static int64_t last = 0, next_sat = 0, next_inet = 0;
    static int inet_lost = 0;
    esp_netif_ip_info_t info;
    Config c = settings::get();
    bool up = joined(info) && info.gw.addr;
    int r = up ? ping_ms(info.gw.addr, 1000) : -1;
    int64_t now = esp_timer_get_time();
    if (s_fresh_watch.exchange(false)) last = now, next_sat = next_inet = 0, inet_lost = 0;
    if (up && now >= next_sat) {
        uint32_t ip = c.net_sat.empty() ? inet_addr("192.168.100.1") : inet_addr(c.net_sat.c_str());
        int t = ip != INADDR_NONE && ip ? ping_ms(ip, 1500) : -1;
        std::lock_guard<std::mutex> l(s_mu);
        // Nothing set and nothing there: no terminal, not a lost one.
        s_sat = t >= 0 ? t : c.net_sat.empty() && s_sat == -2 ? -2 : -1;
        next_sat = now + (s_sat == -2 ? 120000000 : 10000000);
    }
    if (r >= 0 && now >= next_inet) {
        int in = internet();
        inet_lost = in == 1 ? 0 : inet_lost + 1;
        std::lock_guard<std::mutex> l(s_mu);
        s_inet = in;
        if (in == 1) s_inet_seen = true;
        next_inet = esp_timer_get_time() + (in == 1 || !s_inet_seen ? c.net_every : 15) * 1000000LL;
    }
    now = esp_timer_get_time();
    int dt = int(std::min<int64_t>(now - last, 20000000) / 1000);   // ms; a search in between is not counted
    last = now;
    day_step();
    bool ended = false, started = false;
    Outage o = {};
    {
        std::lock_guard<std::mutex> l(s_mu);
        ++s_sent;
        if (r < 0) ++s_lost;
        s_rtt = r;
        s_hist[s_hist_at] = int16_t(r);
        s_hist_at = (s_hist_at + 1) % HIST;
        s_hist_n = std::min(HIST, s_hist_n + 1);
        s_run_lost = r < 0 ? s_run_lost + 1 : 0;
        // The gateway silent three times (6 s), or it answers and the Internet that was there does not, twice.
        int kind = s_run_lost >= 3 ? 0 : s_inet_seen && inet_lost >= 2 ? 1 : -1;
        bool down = kind >= 0 || (s_down && s_run_lost > 0);
        if (down && !s_down) {
            if (s_out.size() >= 60) s_out.erase(s_out.begin());
            int ago = kind == 0 ? 4 : 15;
            s_out.push_back({time(nullptr) - ago, now - ago * 1000000LL, -1, uint8_t(kind)});
            o = s_out.back();
            started = true;
        } else if (!down && s_down && !s_out.empty()) {
            s_out.back().seconds = int((now - s_out.back().start_us) / 1000000);
            o = s_out.back();
            ended = true;
        }
        s_down = down;
        Day &d = s_day[s_day_at % DAY];
        d.seen = uint16_t(std::min(300, d.seen + (dt + 500) / 1000));
        if (down) d.off = uint16_t(std::min(300, d.off + (dt + 500) / 1000));
        if (r >= 0) d.sum += r, ++d.n;
    }
    if (started) card_write("link", when(time(nullptr)) + ",lost," + (o.kind ? "internet" : up ? ip_str(info.gw.addr) : std::string("no network")) + "\n", true);
    if (ended) card_write("link", when(time(nullptr)) + ",back after " + std::to_string(o.seconds) + " s," + std::to_string(r) + " ms\n", true);
}

void start_watch(bool on) {
    if (on) {
        std::lock_guard<std::mutex> l(s_mu);
        s_sent = s_lost = s_hist_n = s_hist_at = s_run_lost = 0;
        s_rtt = -1;
        s_sat = -2;
        s_down = s_inet_seen = false;
        s_out.clear();
        for (auto &d : s_day) d = Day();
        s_day_at = uint32_t(esp_timer_get_time() / 300000000);
        s_fresh_watch = true;
    }
    s_mon = on;
}

void task(void *) {
    int64_t next_watch = 0;
    char last[33] = "";
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(100));
        wifi_ap_record_t ap;
        esp_netif_ip_info_t info;
        if (joined(info) && esp_wifi_sta_get_ap_info(&ap) == ESP_OK && strncmp(last, reinterpret_cast<char *>(ap.ssid), 32)) {
            memcpy(last, ap.ssid, 32);
            forget();
            // The watch goes on after a restart, but only in the network it was started in.
            bool on = settings::get().net_watch == std::string(last);
            if (on != s_mon) start_watch(on);
        }
        int job = s_req.exchange(0);
        if (job) {
            s_busy = true;
            s_stop = false;
            try {
                if (job & WIFI) { s_what = "wifi"; s_prog = 0; do_wifi(); }
                if (job & HOSTS) { s_what = "hosts"; s_prog = 0; do_hosts(); }
                if (job & SUBNETS) { s_what = "subnets"; s_prog = 0; do_subnets(); }
                if (job & PORTS) { s_what = "ports"; s_prog = 0; do_ports(); }
                if (job & LINK) { s_what = "link"; s_prog = 0; do_link(); }
            } catch (const std::bad_alloc &) {
                ESP_LOGW(TAG, "not enough memory for the scan");
            }
            s_what = "";
            s_prog = 0;
            s_busy = false;
        }
        if (s_save.exchange(false)) known_save();
        if (s_mon && esp_timer_get_time() >= next_watch) {
            next_watch = esp_timer_get_time() + 2000000;
            watch_once();
        }
    }
}
#endif
}  // namespace

void start() {
#if defined(BOARD_CARDPUTER)
    if (xTaskCreatePinnedToCore(task, "netscan", 6144, nullptr, 2, nullptr, 0) != pdPASS)
        ESP_LOGE(TAG, "No memory for the network scanner");
#endif
}

bool request(int job) {
#if defined(BOARD_CARDPUTER)
    if (s_busy || s_req) return false;
    esp_netif_ip_info_t info;
    if ((job & (SUBNETS | PORTS | LINK)) && !joined(info)) return false;
    s_req = job;
    return true;
#else
    (void)job;
    return false;
#endif
}

void stop() { s_stop = true; }

void monitor(bool on) {
#if defined(BOARD_CARDPUTER)
    wifi_ap_record_t ap;
    if (on && esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return;
    std::string net = on ? reinterpret_cast<char *>(ap.ssid) : "";
    settings::update([&](Config &c) { c.net_watch = net; });
    if (on != s_mon) start_watch(on);
#else
    (void)on;
#endif
}
bool monitoring() { return s_mon; }
int take_alert() { return s_alert.exchange(0); }
void known(const std::string &mac, bool forget) {
    {
        std::lock_guard<std::mutex> l(s_mu);
        for (size_t i = 0; i < s_hosts.size();) {
            Host &h = s_hosts[i];
            bool hit = mac.empty() || (h.has_mac && mac_str(h.mac) == mac);
            if (hit && forget && (h.src & S_GONE)) { s_hosts.erase(s_hosts.begin() + i); continue; }
            if (hit && !forget) h.src &= ~S_NEW;
            ++i;
        }
    }
    s_save = true;   // the card: by the worker
}

Summary summary() {
    Summary s;
    s.busy = s_busy || s_req;
    s.what = s_what;
    s.progress = s_prog;
    s.mon = s_mon;
#if defined(BOARD_CARDPUTER)
    esp_netif_ip_info_t info;
    if (joined(info)) {
        s.joined = true;
        s.ip = ip_str(info.ip.addr);
        s.gw = ip_str(info.gw.addr);
        s.prefix = prefix_of(info.netmask.addr);
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) s.ssid = reinterpret_cast<char *>(ap.ssid);
    }
#endif
    std::lock_guard<std::mutex> l(s_mu);
    if (s_aps_done) s.aps = int(s_aps.size());
    if (s_hosts_done) {
        s.hosts = 0;
        if (s_fresh >= 0) s.fresh = 0;
        for (auto &h : s_hosts) {
            if (h.src & S_GONE) ++s.gone;
            else ++s.hosts;
            if (s_fresh >= 0 && (h.src & S_NEW)) ++s.fresh;
        }
    }
    s.down = s_down;
    s.sat = s_sat;
#if defined(BOARD_CARDPUTER)
    for (auto &d : s_day) s.off_s += d.off;
#endif
    int64_t day_ago = esp_timer_get_time() - 86400000000LL;
    for (auto &o : s_out) if (o.start_us > day_ago) ++s.day_outs;
    if (s_sub_done) s.subnets = int(s_subnets.size());
    s.checked = s_checked;
    s.open = s_checked >= 0 ? int(s_open.size()) : -1;
    s.inet = s_inet;
    s.dns = s_dns;
    s.sent = s_sent;
    s.lost = s_lost;
    s.rtt = s_rtt;
    int sum = 0, n = 0;
    for (int i = 0; i < s_hist_n; ++i)
        if (s_hist[i] >= 0) sum += s_hist[i], ++n;
    s.rtt_avg = n ? sum / n : -1;
    s.outages = int(s_out.size());
    s.file = s_file;
    return s;
}

std::vector<Choice> wifi_choices() {
    std::lock_guard<std::mutex> l(s_mu);
    std::vector<Choice> v;
    for (auto &a : s_aps) {
        // Another Kamerton has the same addresses as the own network: cannot join.
        if (!a.ssid[0] || !strcmp(a.ssid, SETUP_AP_SSID)) continue;
        if (std::any_of(v.begin(), v.end(), [&](const Choice &c) { return c.ssid == a.ssid; })) continue;
        v.push_back({a.ssid, a.rssi, a.auth == WIFI_AUTH_OPEN, a.auth == WIFI_AUTH_WPA2_ENTERPRISE});
    }
    return v;
}

void json(const std::function<bool(const char *, size_t)> &out) {
    Summary sm = summary();
    char b[360];
    auto put = [&](const std::string &s) { return out(s.data(), s.size()); };
    snprintf(b, sizeof b,
             "{\"busy\":%s,\"what\":\"%s\",\"progress\":%.2f,\"joined\":%s,\"ssid\":%s,\"ip\":\"%s\",\"gw\":\"%s\",\"prefix\":%d,"
             "\"file\":%s,",
             sm.busy ? "true" : "false", sm.what, sm.progress, sm.joined ? "true" : "false", jstr(sm.ssid.c_str()).c_str(),
             sm.ip.c_str(), sm.gw.c_str(), sm.prefix, jstr(sm.file.c_str()).c_str());
    if (!out(b, strlen(b))) return;
    std::unique_lock<std::mutex> l(s_mu);
    // Wi-Fi
    std::string t = "\"wifi\":" + (s_aps_done ? "{\"t\":" + jstr(when(s_aps_t).c_str()) + ",\"list\":[" : std::string("null"));
    if (!put(t)) return;
    if (s_aps_done) {
        for (size_t i = 0; i < s_aps.size(); ++i) {
            const Ap &a = s_aps[i];
            snprintf(b, sizeof b, "%s{\"s\":%s,\"b\":\"%s\",\"c\":%u,\"r\":%d,\"a\":\"%s\",\"p\":\"%s\"}", i ? "," : "",
                     jstr(a.ssid).c_str(), mac_str(a.bssid).c_str(), a.ch, a.rssi, auth_name(a.auth), a.phy);
            if (!out(b, strlen(b))) return;
        }
        if (!put("]}")) return;
    }
    // devices
    t = ",\"hosts\":" + (s_hosts_done ? "{\"t\":" + jstr(when(s_hosts_t).c_str()) + ",\"range\":" + jstr(s_range.c_str()) + ",\"list\":[" : std::string("null"));
    if (!put(t)) return;
    if (s_hosts_done) {
        for (size_t i = 0; i < s_hosts.size(); ++i) {
            const Host &h = s_hosts[i];
            snprintf(b, sizeof b, "%s{\"ip\":\"%s\",\"mac\":\"%s\",\"mk\":%s,\"n\":%s,\"svc\":%s,\"src\":%u}", i ? "," : "", ip_str(h.ip).c_str(),
                     h.has_mac ? mac_str(h.mac).c_str() : "", jstr(maker(h).c_str()).c_str(), jstr(h.name).c_str(), jstr(h.svc).c_str(), h.src);
            if (!out(b, strlen(b))) return;
        }
        if (!put("]}")) return;
    }
    // subnets
    t = ",\"subnets\":" + (s_sub_done ? "{\"t\":" + jstr(when(s_sub_t).c_str()) + ",\"list\":[" : std::string("null"));
    if (!put(t)) return;
    if (s_sub_done) {
        for (size_t i = 0; i < s_subnets.size(); ++i) {
            snprintf(b, sizeof b, "%s{\"gw\":\"%s\",\"rtt\":%d}", i ? "," : "", ip_str(s_subnets[i].gw).c_str(), s_subnets[i].rtt);
            if (!out(b, strlen(b))) return;
        }
        if (!put("]}")) return;
    }
    // ports
    t = ",\"ports\":" + (s_checked >= 0 ? "{\"t\":" + jstr(when(s_open_t).c_str()) + ",\"checked\":" + std::to_string(s_checked) + ",\"list\":[" : std::string("null"));
    if (!put(t)) return;
    if (s_checked >= 0) {
        for (size_t i = 0; i < s_open.size(); ++i) {
            snprintf(b, sizeof b, "%s[\"%s\",%u]", i ? "," : "", ip_str(s_open[i].ip).c_str(), s_open[i].port);
            if (!out(b, strlen(b))) return;
        }
        if (!put("]}")) return;
    }
    snprintf(b, sizeof b, ",\"fresh\":%d,\"inet\":%d,\"dns\":\"%s\"", sm.fresh, s_inet, s_dns.c_str());
    if (!out(b, strlen(b))) return;
    // link watch
    snprintf(b, sizeof b, ",\"mon\":{\"on\":%s,\"sent\":%d,\"lost\":%d,\"rtt\":%d,\"avg\":%d,\"hist\":[", sm.mon ? "true" : "false",
             s_sent, s_lost, s_rtt, sm.rtt_avg);
    if (!out(b, strlen(b))) return;
    for (int i = 0; i < s_hist_n; ++i) {
        int k = (s_hist_at - s_hist_n + i + HIST) % HIST;
        snprintf(b, sizeof b, "%s%d", i ? "," : "", s_hist[k]);
        if (!out(b, strlen(b))) return;
    }
    snprintf(b, sizeof b, "],\"sat\":%d,\"off\":%d,\"n\":%d,\"down\":%s,\"day\":[", s_sat, sm.off_s, sm.day_outs, s_down ? "true" : "false");
    if (!out(b, strlen(b))) return;
#if defined(BOARD_CARDPUTER)
    // the last 24 h by 5 minutes, oldest first, from the first one watched: [seconds without a link, ping]
    bool any = false;
    for (int i = 1; i <= DAY; ++i) {
        const Day &d = s_day[(s_day_at + i) % DAY];
        if (!any && !d.seen) continue;
        snprintf(b, sizeof b, d.seen ? "%s[%u,%d]" : "%snull", any ? "," : "", d.off, d.n ? int(d.sum / d.n) : -1);
        any = true;
        if (!out(b, strlen(b))) return;
    }
#endif
    if (!put("],\"out\":[")) return;
    for (size_t i = 0; i < s_out.size(); ++i) {
        int sec = s_out[i].seconds >= 0 ? s_out[i].seconds : int((esp_timer_get_time() - s_out[i].start_us) / 1000000);
        snprintf(b, sizeof b, "%s{\"t\":%s,\"s\":%d,\"k\":%u,\"now\":%s}", i ? "," : "", jstr(when(s_out[i].start).c_str()).c_str(), sec, s_out[i].kind,
                 s_out[i].seconds < 0 ? "true" : "false");
        if (!out(b, strlen(b))) return;
    }
    put("]}}");
}
}  // namespace netscan
