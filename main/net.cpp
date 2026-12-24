#include "net.h"

#include <cJSON.h>
#include <esp_event.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_netif_sntp.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <lwip/sockets.h>
#include <mdns.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

#include "config.h"
#include "settings.h"

namespace net {
namespace {
const char *TAG = "net";

constexpr EventBits_t BIT_GOT_IP = BIT0;
constexpr EventBits_t BIT_DISCONNECTED = BIT1;
constexpr EventBits_t BIT_RELOAD = BIT2;
constexpr EventBits_t BIT_WAKE = BIT3;
std::atomic<bool> s_asleep{false};

EventGroupHandle_t s_events;
esp_netif_t *s_sta = nullptr;
esp_netif_t *s_ap = nullptr;
std::mutex s_mu;          // guards the strings below (short holds only)
std::mutex s_scan_mu;     // one scan at a time (a scan takes ~2 s)
std::string s_ip, s_ssid;
std::atomic<bool> s_connected{false}, s_ap_on{false};
std::atomic<int> s_rssi{0};
std::atomic<uint32_t> s_rev{1};
bool s_sntp = false, s_mdns = false;

struct Seen { std::string ssid; int rssi; bool open; };
std::vector<Seen> s_last_scan;
WifiNet s_want;                   // guarded by s_mu
bool s_want_set = false;
std::string s_prefer;             // the network chosen last: tried first (manager task only)
std::atomic<Join> s_join{Join::NONE};
std::atomic<int> s_reason{0};     // why the last attempt ended

Join why(int reason) {
    switch (reason) {
    case WIFI_REASON_AUTH_EXPIRE: case WIFI_REASON_MIC_FAILURE: case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL: case WIFI_REASON_HANDSHAKE_TIMEOUT: return Join::BAD_PASS;
    case WIFI_REASON_NO_AP_FOUND: case WIFI_REASON_BEACON_TIMEOUT: return Join::NOT_FOUND;
    default: return Join::FAILED;
    }
}

void on_event(void *, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        auto *d = static_cast<wifi_event_sta_disconnected_t *>(data);
        ESP_LOGW(TAG, "Disconnected, reason %d", d->reason);
        s_reason = d->reason;
        s_connected = false;
        s_rssi = 0;
        ++s_rev;
        xEventGroupSetBits(s_events, BIT_DISCONNECTED);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        auto *e = static_cast<ip_event_got_ip_t *>(data);
        char ip[16];
        snprintf(ip, sizeof(ip), IPSTR, IP2STR(&e->ip_info.ip));
        {
            std::lock_guard<std::mutex> l(s_mu);
            s_ip = ip;
        }
        ESP_LOGI(TAG, "Connected, IP %s", ip);
        s_connected = true;
        ++s_rev;
        xEventGroupSetBits(s_events, BIT_GOT_IP);
    }
}

// ---------- captive DNS for the setup network ----------
void dns_task(void *) {
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(53);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (sock < 0 || bind(sock, (sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "DNS socket failed");
        if (sock >= 0) close(sock);
        vTaskDelete(nullptr);
        return;
    }
    timeval tv = {1, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    uint8_t buf[512];
    while (true) {
        if (!s_ap_on) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        sockaddr_in from;
        socklen_t flen = sizeof(from);
        int n = recvfrom(sock, buf, sizeof(buf) - 16, 0, (sockaddr *)&from, &flen);
        if (n < 17 || buf[4] != 0 || buf[5] != 1) continue;   // exactly one question
        // Cut the packet after the question (drops EDNS records), then answer
        // with 192.168.4.1: one A record pointing back to the question name.
        int q = 12;
        while (q < n && buf[q] != 0) q += buf[q] + 1;
        q += 5;                                                // zero byte + type + class
        if (q > n) continue;
        n = q;
        buf[2] = 0x81; buf[3] = 0x80;               // response, recursion available
        buf[6] = 0; buf[7] = 1;                      // one answer
        buf[8] = buf[9] = buf[10] = buf[11] = 0;
        const uint8_t answer[16] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 192, 168, 4, 1};
        memcpy(buf + n, answer, sizeof(answer));
        sendto(sock, buf, n + sizeof(answer), 0, (sockaddr *)&from, flen);
    }
}

// The own network is always on; with `sta` the stick also joins known networks.
// Called again on every reload: the AP password may have changed.
void set_mode(bool sta) {
    wifi_mode_t mode = sta ? WIFI_MODE_APSTA : WIFI_MODE_AP;
    wifi_mode_t cur = WIFI_MODE_NULL;
    esp_wifi_get_mode(&cur);
    if (!sta && cur != WIFI_MODE_AP && s_connected) esp_wifi_disconnect();
    if (cur != mode && esp_wifi_set_mode(mode) != ESP_OK) return;
    wifi_config_t ap = {};
    strcpy(reinterpret_cast<char *>(ap.ap.ssid), SETUP_AP_SSID);
    ap.ap.ssid_len = strlen(SETUP_AP_SSID);
    ap.ap.channel = 1;
    ap.ap.max_connection = 4;
    ap.ap.csa_count = 8;   // joining a network moves the own one to its channel: tell the phones 8 beacons ahead
    std::string pass = settings::ap_pass();
    if (pass.size() >= 8 && pass.size() <= 63) {
        memcpy(ap.ap.password, pass.data(), pass.size());
        ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        ap.ap.authmode = WIFI_AUTH_OPEN;
    }
    wifi_config_t old = {};
    esp_wifi_get_config(WIFI_IF_AP, &old);
    if (cur != mode || memcmp(old.ap.ssid, ap.ap.ssid, sizeof(ap.ap.ssid)) || memcmp(old.ap.password, ap.ap.password, sizeof(ap.ap.password)) || old.ap.authmode != ap.ap.authmode)
        esp_wifi_set_config(WIFI_IF_AP, &ap);
    if (!s_ap_on) {
        s_ap_on = true;
        ++s_rev;
        static bool dns_started = false;
        if (!dns_started) dns_started = xTaskCreatePinnedToCore(dns_task, "dns", 3072, nullptr, 2, nullptr, 0) == pdPASS;
    }
    if (cur != mode)
        ESP_LOGI(TAG, "Own network " SETUP_AP_SSID " (http://192.168.4.1)%s", sta ? " + known Wi-Fi networks" : " only");
}

void start_services() {
    if (!s_sntp) {
        esp_sntp_config_t c = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        esp_netif_sntp_init(&c);
        s_sntp = true;
    }
    if (!s_mdns && mdns_init() == ESP_OK) {
        std::string host = settings::hostname();
        mdns_hostname_set(host.c_str());
        mdns_instance_name_set(DEVICE_NAME);
        mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
        s_mdns = true;
    }
}

std::vector<Seen> do_scan() {
    std::vector<Seen> out;
    wifi_scan_config_t sc = {};
    sc.show_hidden = false;
    if (esp_wifi_scan_start(&sc, true) != ESP_OK) return out;
    uint16_t n = 0;
    esp_wifi_scan_get_ap_num(&n);
    n = std::min<uint16_t>(n, 30);
    std::vector<wifi_ap_record_t> rec(n);
    if (n && esp_wifi_scan_get_ap_records(&n, rec.data()) == ESP_OK) {
        for (uint16_t i = 0; i < n; ++i) {
            std::string ssid(reinterpret_cast<char *>(rec[i].ssid));
            if (ssid.empty()) continue;
            auto it = std::find_if(out.begin(), out.end(), [&](const Seen &s) { return s.ssid == ssid; });
            if (it == out.end()) out.push_back({ssid, rec[i].rssi, rec[i].authmode == WIFI_AUTH_OPEN});
            else it->rssi = std::max<int>(it->rssi, rec[i].rssi);
        }
    } else {
        esp_wifi_clear_ap_list();
    }
    std::sort(out.begin(), out.end(), [](const Seen &a, const Seen &b) { return a.rssi > b.rssi; });
    return out;
}

bool connect_to(const WifiNet &w) {
    wifi_config_t c = {};
    // A 32-byte SSID / 64-byte key fills the field without a terminator (allowed).
    memcpy(c.sta.ssid, w.ssid.data(), std::min(w.ssid.size(), sizeof(c.sta.ssid)));
    memcpy(c.sta.password, w.pass.data(), std::min(w.pass.size(), sizeof(c.sta.password)));
    c.sta.threshold.authmode = w.pass.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK;
    c.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    c.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    c.sta.pmf_cfg.capable = true;
    esp_wifi_set_config(WIFI_IF_STA, &c);
    xEventGroupClearBits(s_events, BIT_GOT_IP | BIT_DISCONNECTED);
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_ssid = w.ssid;
    }
    ++s_rev;
    ESP_LOGI(TAG, "Connecting to \"%s\"", w.ssid.c_str());
    if (esp_wifi_connect() != ESP_OK) return false;
    EventBits_t b = xEventGroupWaitBits(s_events, BIT_GOT_IP | BIT_DISCONNECTED, pdFALSE, pdFALSE, pdMS_TO_TICKS(20000));
    if (b & BIT_GOT_IP) return true;
    esp_wifi_disconnect();
    return false;
}

void manager_task(void *) {
    int64_t offline_since = esp_timer_get_time();
    while (true) {
        while (s_asleep) xEventGroupWaitBits(s_events, BIT_WAKE, pdTRUE, pdFALSE, pdMS_TO_TICKS(2000));   // radio off: nothing to manage
        bool sta = settings::sta();
        WifiNet want;
        bool asked = false;
        {
            std::lock_guard<std::mutex> l(s_mu);
            if (s_want_set) want = s_want, s_want_set = false, asked = true;
        }
        if (asked) xEventGroupClearBits(s_events, BIT_RELOAD);
        set_mode(sta || asked);
        auto known = settings::wifi();
        if (!asked && (!sta || known.empty())) {
            if (s_connected) { s_connected = false; s_rssi = 0; ++s_rev; }
            xEventGroupWaitBits(s_events, BIT_RELOAD, pdTRUE, pdFALSE, portMAX_DELAY);
            continue;
        }
        std::vector<Seen> seen;
        bool ok = false;
        if (asked) {
            s_reason = 0;
            for (int i = 0; i < 2 && !ok; ++i) ok = connect_to(want);
            if (ok) {
                s_prefer = want.ssid;
                known.erase(std::remove_if(known.begin(), known.end(), [&](const WifiNet &w) { return w.ssid == want.ssid; }), known.end());
                known.insert(known.begin(), want);
                settings::set_wifi(known);
                settings::update([](Config &c) { c.sta = true; });
            }
            s_join = ok ? Join::OK : why(s_reason);
            ++s_rev;
            if (!ok) continue;      // back to the known networks
        } else {
            std::lock_guard<std::mutex> l(s_scan_mu);
            seen = do_scan();
            s_last_scan = seen;
        }
        std::stable_partition(seen.begin(), seen.end(), [](const Seen &s) { return s.ssid == s_prefer; });
        for (auto &s : seen) {  // strongest first
            auto it = std::find_if(known.begin(), known.end(), [&](const WifiNet &w) { return w.ssid == s.ssid; });
            if (it == known.end()) continue;
            if (connect_to(*it)) { ok = true; break; }
        }
        if (ok) {
            start_services();
            // Stay here until the link drops or the list changes.
            // xEventGroupWaitBits returns all bits (BIT_GOT_IP stays set), so
            // mask: in 0.1 the signal level was never read and stayed 0.
            EventBits_t b = 0;
            bool first = true;
            while (!(b & (BIT_DISCONNECTED | BIT_RELOAD))) {
                b = first ? 0
                          : xEventGroupWaitBits(s_events, BIT_DISCONNECTED | BIT_RELOAD, pdTRUE, pdFALSE, pdMS_TO_TICKS(5000)) &
                                (BIT_DISCONNECTED | BIT_RELOAD);
                first = false;
                wifi_ap_record_t info;
                if (!b && s_connected && esp_wifi_sta_get_ap_info(&info) == ESP_OK) {
                    int old = s_rssi.exchange(info.rssi);
                    if (old - info.rssi > 3 || info.rssi - old > 3) ++s_rev;
                }
            }
            if (b & BIT_RELOAD) esp_wifi_disconnect();
            offline_since = esp_timer_get_time();
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        // No known network around: look again later. A scan hops channels and
        // briefly disturbs phones on the own network, so not too often.
        int64_t off = esp_timer_get_time() - offline_since;
        xEventGroupWaitBits(s_events, BIT_RELOAD, pdTRUE, pdFALSE, pdMS_TO_TICKS(off < 60000000LL ? 10000 : 60000));
    }
}

}  // namespace

void start() {
    s_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    s_sta = esp_netif_create_default_wifi_sta();
    s_ap = esp_netif_create_default_wifi_ap();
    std::string host = settings::hostname();
    esp_netif_set_hostname(s_sta, host.c_str());

    wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wc));
    esp_wifi_set_storage(WIFI_STORAGE_RAM);   // our own list lives in NVS
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr);
    esp_wifi_set_mode(WIFI_MODE_AP);
    ESP_ERROR_CHECK(esp_wifi_start());
    set_mode(settings::sta());               // own network right away
    start_services();                        // mDNS also answers on the own network
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);       // radio sleeps between beacons: much cooler; streams are buffered

    xTaskCreatePinnedToCore(manager_task, "wifi_mgr", 4608, nullptr, 3, nullptr, 0);
}

void reload() { xEventGroupSetBits(s_events, BIT_RELOAD); }
void join(const std::string &ssid, const std::string &pass) {
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_want = {ssid, pass};
        s_want_set = true;
    }
    s_join = Join::TRYING;
    ++s_rev;
    reload();
}
Join join_state() { return s_join; }
bool asleep() { return s_asleep; }
int ap_stations() {
    wifi_sta_list_t l = {};
    return !s_asleep && esp_wifi_ap_get_sta_list(&l) == ESP_OK ? l.num : 0;
}
bool sleep(bool on) {
    if (on == s_asleep) return true;
    if (on) {
        std::unique_lock<std::mutex> l(s_scan_mu, std::try_to_lock);   // not in the middle of a scan
        if (!l.owns_lock()) return false;
        s_asleep = true;
        esp_wifi_stop();
        s_connected = false;
        s_rssi = 0;
        s_ap_on = false;
        ++s_rev;
        ESP_LOGI(TAG, "Radio off (deep standby)");
    } else {
        esp_err_t e = esp_wifi_start();
        if (e != ESP_OK) ESP_LOGW(TAG, "Radio on: %s", esp_err_to_name(e));
        esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        s_asleep = false;
        ++s_rev;
        xEventGroupSetBits(s_events, BIT_WAKE | BIT_RELOAD);   // the manager starts over: own network, known networks, mDNS
        ESP_LOGI(TAG, "Radio on again");
    }
    return true;
}
bool connected() { return s_connected; }
bool ap_active() { return s_ap_on; }
int rssi() { return s_rssi; }
uint32_t revision() { return s_rev; }

int bars() {
    if (!s_connected) return 0;
    int r = s_rssi;
    return r == 0 || r > -60 ? 3 : r > -72 ? 2 : 1;
}

std::string ip() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_connected ? s_ip : (s_ap_on ? "192.168.4.1" : "");
}

std::string ssid() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_ssid;
}

std::string scan_json() {
    std::vector<Seen> seen;
    {
        std::lock_guard<std::mutex> l(s_scan_mu);
        // Scanning is allowed while connected; while the manager is connecting
        // the cached list from its last scan is returned instead.
        if (s_connected || s_ap_on) {
            // Own-network-only mode has no station interface: switch it on for the scan, then back.
            wifi_mode_t cur = WIFI_MODE_NULL;
            esp_wifi_get_mode(&cur);
            bool tmp = cur == WIFI_MODE_AP && !settings::sta();
            if (tmp) esp_wifi_set_mode(WIFI_MODE_APSTA);
            auto r = do_scan();
            if (tmp) esp_wifi_set_mode(WIFI_MODE_AP);
            if (!r.empty() || !tmp) s_last_scan = r;
        }
        seen = s_last_scan;
    }
    cJSON *arr = cJSON_CreateArray();
    for (auto &s : seen) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "ssid", s.ssid.c_str());
        cJSON_AddNumberToObject(o, "rssi", s.rssi);
        cJSON_AddBoolToObject(o, "open", s.open);
        cJSON_AddItemToArray(arr, o);
    }
    char *p = cJSON_PrintUnformatted(arr);
    std::string out = p ? p : "[]";
    cJSON_free(p);
    cJSON_Delete(arr);
    return out;
}
}  // namespace net
