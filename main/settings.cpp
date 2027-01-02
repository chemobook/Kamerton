#include "settings.h"

#include <bootloader_random.h>
#include <cJSON.h>
#include <esp_app_desc.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <nvs.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <type_traits>

#include "config.h"

namespace settings {
namespace {
const char *TAG = "settings";
const char *NS = "vibro";
constexpr size_t MAX_WIFI = 10;
constexpr size_t MAX_PROFILES_JSON = 3900;   // NVS string limit 4000; NVS is shared with other firmware
constexpr size_t MAX_VESSEL_JSON = 2500;
constexpr int64_t SAVE_DELAY_US = 3 * 1000 * 1000;

std::mutex s_mu;
Config s_cfg;
std::string s_random_pass;
std::vector<WifiNet> s_wifi;
std::string s_profiles = "[]";
std::string s_vessel = "{}";
uint32_t s_mrev = 1;
uint32_t s_rev = 1;
bool s_dirty_cfg = false, s_dirty_wifi = false, s_dirty_prof = false, s_dirty_vessel = false;
int64_t s_dirty_at = 0;

// ---------- NVS helpers ----------
std::string nvs_str(const char *ns, const char *key) {
    nvs_handle_t h;
    std::string out;
    if (nvs_open(ns, NVS_READONLY, &h) != ESP_OK) return out;
    size_t len = 0;
    if (nvs_get_str(h, key, nullptr, &len) == ESP_OK && len > 1 && len < 16384) {
        out.resize(len);
        if (nvs_get_str(h, key, out.data(), &len) == ESP_OK) {
            while (!out.empty() && out.back() == '\0') out.pop_back();
        } else {
            out.clear();
        }
    }
    nvs_close(h);
    return out;
}

bool nvs_put(const char *ns, const char *key, const std::string &value) {
    nvs_handle_t h;
    if (nvs_open(ns, NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_str(h, key, value.c_str()) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!ok) ESP_LOGE(TAG, "NVS write %s/%s failed", ns, key);
    return ok;
}

// Frees the tree, also when memory runs out. "" = no memory.
std::string to_string(cJSON *j) {
    struct Own { cJSON *j; char *p; ~Own() { cJSON_free(p); cJSON_Delete(j); } } o{j, cJSON_PrintUnformatted(j)};
    return o.p ? o.p : "";
}

template <typename T>
T clampv(T v, T lo, T hi) { return std::max(lo, std::min(hi, v)); }

bool pow2(int n) { return n > 0 && (n & (n - 1)) == 0; }

// ---------- Wi-Fi list ----------
std::string wifi_to_string(const std::vector<WifiNet> &list) {
    cJSON *arr = cJSON_CreateArray();
    for (auto &w : list) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "s", w.ssid.c_str());
        cJSON_AddStringToObject(o, "p", w.pass.c_str());
        if (!cJSON_AddItemToArray(arr, o)) cJSON_Delete(o);
    }
    return to_string(arr);
}

std::vector<WifiNet> wifi_from_string(const std::string &s) {
    std::vector<WifiNet> list;
    cJSON *arr = cJSON_Parse(s.c_str());
    if (cJSON_IsArray(arr)) {
        cJSON *o;
        cJSON_ArrayForEach(o, arr) {
            cJSON *ss = cJSON_GetObjectItem(o, "s"), *pp = cJSON_GetObjectItem(o, "p");
            if (cJSON_IsString(ss) && cJSON_IsString(pp) && strlen(ss->valuestring) <= 32 &&
                strlen(pp->valuestring) <= 64 && ss->valuestring[0])
                list.push_back({ss->valuestring, pp->valuestring});
            if (list.size() >= MAX_WIFI) break;
        }
    }
    cJSON_Delete(arr);
    return list;
}

// First start: take the networks the stock xiaozhi firmware on this stick already
// knows, read-only.
std::vector<WifiNet> import_wifi() {
    std::vector<WifiNet> list;
    for (int i = 0; i < int(MAX_WIFI); ++i) {
        std::string sk = i ? "ssid" + std::to_string(i) : "ssid";
        std::string pk = i ? "password" + std::to_string(i) : "password";
        std::string ssid = nvs_str("wifi", sk.c_str());
        if (!ssid.empty()) list.push_back({ssid, nvs_str("wifi", pk.c_str())});
    }
    if (!list.empty()) ESP_LOGI(TAG, "Wi-Fi list taken from xiaozhi (%u networks)", unsigned(list.size()));
    return list;
}

// ---------- config <-> JSON ----------
cJSON *cfg_to_json(const Config &c) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "sensor", c.sensor);
    cJSON_AddNumberToObject(o, "range_g", c.range_g);
    cJSON_AddNumberToObject(o, "fft_n", c.fft_n);
    cJSON_AddNumberToObject(o, "averages", c.averages);
    cJSON_AddNumberToObject(o, "axis", c.axis);
    cJSON_AddNumberToObject(o, "shaft", c.shaft);
    cJSON_AddNumberToObject(o, "f_lo", c.f_lo);
    cJSON_AddNumberToObject(o, "f_hi", c.f_hi);
    cJSON_AddNumberToObject(o, "hf_lo", c.hf_lo);
    cJSON_AddNumberToObject(o, "zone_ab", c.zone_ab);
    cJSON_AddNumberToObject(o, "zone_bc", c.zone_bc);
    cJSON_AddNumberToObject(o, "zone_cd", c.zone_cd);
    cJSON_AddNumberToObject(o, "pin_sck", c.pin_sck);
    cJSON_AddNumberToObject(o, "pin_mosi", c.pin_mosi);
    cJSON_AddNumberToObject(o, "pin_miso", c.pin_miso);
    cJSON_AddNumberToObject(o, "pin_cs", c.pin_cs);
    cJSON_AddNumberToObject(o, "brightness", c.brightness);
    cJSON_AddBoolToObject(o, "flip", c.flip);
    cJSON_AddStringToObject(o, "hostname", c.hostname.c_str());
    cJSON_AddStringToObject(o, "ap_pass", c.ap_pass.c_str());
    cJSON_AddBoolToObject(o, "sta", c.sta);
    cJSON_AddStringToObject(o, "lang", c.en ? "en" : "ru");
    cJSON_AddStringToObject(o, "tz", c.tz.c_str());
    if (board::CARDPUTER) {
        cJSON_AddStringToObject(o, "net_watch", c.net_watch.c_str());
        cJSON_AddStringToObject(o, "net_sat", c.net_sat.c_str());
        cJSON_AddNumberToObject(o, "net_every", c.net_every);
        cJSON_AddNumberToObject(o, "ser_baud", c.ser_baud);
        cJSON_AddNumberToObject(o, "ser_bits", c.ser_bits);
        cJSON_AddNumberToObject(o, "ser_par", c.ser_par);
        cJSON_AddNumberToObject(o, "ser_stop", c.ser_stop);
        cJSON_AddNumberToObject(o, "ser_pin", c.ser_pin);
        cJSON_AddBoolToObject(o, "ser_hex", c.ser_hex);
    }
    return o;
}

bool hat_pin_ok(int p) {
#if defined(BOARD_CARDPUTER)
    // EXT header and Grove of the Cardputer ADV (G8/G9 are the internal I2C: keyboard and BMI270)
    for (int ok : {1, 2, 3, 4, 5, 6, 7, 13, 14, 15, 39, 40}) if (p == ok) return true;
#else
    for (int ok : {1, 2, 3, 4, 5, 6, 7, 8, 43, 44}) if (p == ok) return true;
#endif
    return false;
}

void apply(Config &c, cJSON *o) {
    auto num = [&](const char *k, auto &field, double lo, double hi) {
        cJSON *v = cJSON_GetObjectItem(o, k);
        if (cJSON_IsNumber(v) && std::isfinite(v->valuedouble))
            field = static_cast<std::remove_reference_t<decltype(field)>>(clampv(v->valuedouble, lo, hi));
    };
    auto str = [&](const char *k, std::string &field, size_t max) {
        cJSON *v = cJSON_GetObjectItem(o, k);
        if (cJSON_IsString(v) && strlen(v->valuestring) <= max) field = v->valuestring;
    };
    num("sensor", c.sensor, 0, 2);
    int range = c.range_g;
    num("range_g", range, 2, 16);
    if (range == 2 || range == 4 || range == 6 || range == 8 || range == 16) c.range_g = range;
    int n = c.fft_n;
    num("fft_n", n, cfg::MIN_FFT, cfg::MAX_FFT);
    if (pow2(n)) c.fft_n = n;
    num("averages", c.averages, 1, 32);
    num("axis", c.axis, 0, 3);
    num("shaft", c.shaft, 0, 3);
    num("f_lo", c.f_lo, 1, 200);
    num("f_hi", c.f_hi, 50, 10000);
    num("hf_lo", c.hf_lo, 50, 10000);
    num("zone_ab", c.zone_ab, 0.1, 100);
    num("zone_bc", c.zone_bc, 0.1, 100);
    num("zone_cd", c.zone_cd, 0.1, 100);
    for (auto [k, f] : {std::pair<const char *, int8_t *>{"pin_sck", &c.pin_sck}, {"pin_mosi", &c.pin_mosi},
                        {"pin_miso", &c.pin_miso}, {"pin_cs", &c.pin_cs}}) {
        cJSON *v = cJSON_GetObjectItem(o, k);
        if (cJSON_IsNumber(v) && hat_pin_ok(v->valueint)) *f = int8_t(v->valueint);
    }
    num("brightness", c.brightness, 1, 5);
    cJSON *fl = cJSON_GetObjectItem(o, "flip");
    if (cJSON_IsBool(fl)) c.flip = cJSON_IsTrue(fl);
    cJSON *st = cJSON_GetObjectItem(o, "sta");
    if (cJSON_IsBool(st)) c.sta = cJSON_IsTrue(st);
    cJSON *lg = cJSON_GetObjectItem(o, "lang");
    if (cJSON_IsString(lg)) c.en = strcmp(lg->valuestring, "ru") != 0;
    str("hostname", c.hostname, 31);
    str("ap_pass", c.ap_pass, 63);
    str("tz", c.tz, 47);
    if (board::CARDPUTER) {
        str("net_watch", c.net_watch, 32);
        str("net_sat", c.net_sat, 15);
        if (cJSON *v = cJSON_GetObjectItem(o, "net_every"); cJSON_IsNumber(v)) c.net_every = uint16_t(std::clamp(v->valuedouble, 15.0, 3600.0));
        // The serial monitor: a speed from the list only (the UART divider takes any, the screen offers these)
        if (cJSON *v = cJSON_GetObjectItem(o, "ser_baud"); cJSON_IsNumber(v) && v->valuedouble >= 300 && v->valuedouble <= 921600) c.ser_baud = uint32_t(v->valuedouble);
        num("ser_bits", c.ser_bits, 5, 8);
        num("ser_par", c.ser_par, 0, 2);
        num("ser_stop", c.ser_stop, 1, 2);
        if (cJSON *v = cJSON_GetObjectItem(o, "ser_pin"); cJSON_IsNumber(v)) {
            for (int ok : {1, 2, 15}) if (v->valueint == ok) c.ser_pin = int8_t(ok);
        }
        if (cJSON *v = cJSON_GetObjectItem(o, "ser_hex"); cJSON_IsBool(v)) c.ser_hex = cJSON_IsTrue(v);
    }
    if (!c.ap_pass.empty() && c.ap_pass.size() < 8) c.ap_pass.clear();   // WPA2 needs 8+
    if (c.ap_pass == OLD_AP_PASS) c.ap_pass.clear();   // everybody knows it
    if (c.f_hi <= c.f_lo + 10) c.f_hi = c.f_lo + 10;
}

// The password of the own network: 8 random characters, made when a firmware starts for the first time and kept
// until the next one. NVS "appass" = "<firmware>:<password>". Called before the radio starts, so the random
// numbers need the bootloader's noise source.
void make_random_pass() {
    char fw[17] = "";
    esp_app_get_elf_sha256(fw, sizeof fw);
    std::string stored = nvs_str(NS, "appass"), head = std::string(fw) + ":";
    if (stored.size() == head.size() + 8 && stored.compare(0, head.size(), head) == 0) {
        s_random_pass = stored.substr(head.size());
        return;
    }
    static const char A[] = "abcdefghjkmnpqrstuvwxyz23456789";   // nothing that looks alike: no 0 o 1 l i
    constexpr int N = sizeof A - 1;
    s_random_pass.clear();
    bootloader_random_enable();
    while (s_random_pass.size() < 8) {
        uint32_t v = esp_random() >> 24;
        if (v < 256 / N * N) s_random_pass += A[v % N];              // every character equally likely
    }
    bootloader_random_disable();
    ESP_LOGI(TAG, "New firmware: new password of the own network");
    if (!nvs_put(NS, "appass", head + s_random_pass)) ESP_LOGW(TAG, "password not saved");
}

void mark(bool &flag) {
    flag = true;
    s_dirty_at = esp_timer_get_time();
    ++s_rev;
}
}  // namespace

void load() {
    std::lock_guard<std::mutex> l(s_mu);
    std::string c = nvs_str(NS, "cfg");
    if (!c.empty()) {
        cJSON *o = cJSON_Parse(c.c_str());
        if (cJSON_IsObject(o)) apply(s_cfg, o);
        cJSON_Delete(o);
    }
    make_random_pass();
    std::string w = nvs_str(NS, "wifi");
    if (w.empty()) {
        s_wifi = import_wifi();
        if (!s_wifi.empty()) mark(s_dirty_wifi);
    } else {
        s_wifi = wifi_from_string(w);
    }
    std::string p = nvs_str(NS, "profiles");
    if (!p.empty()) s_profiles = p;
    std::string v = nvs_str(NS, "vessel");
    if (!v.empty()) s_vessel = v;
    ESP_LOGI(TAG, "Loaded: sensor %d, range %d g, FFT %d, %u networks", s_cfg.sensor, s_cfg.range_g, s_cfg.fft_n,
             unsigned(s_wifi.size()));
}

Config get() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_cfg;
}

void update(const std::function<void(Config &)> &change) {
    std::lock_guard<std::mutex> l(s_mu);
    change(s_cfg);
    mark(s_dirty_cfg);
}

uint32_t revision() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_rev;
}

std::vector<WifiNet> wifi() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_wifi;
}

void set_wifi(const std::vector<WifiNet> &list) {
    std::lock_guard<std::mutex> l(s_mu);
    s_wifi = list;
    if (s_wifi.size() > MAX_WIFI) s_wifi.resize(MAX_WIFI);
    mark(s_dirty_wifi);
}

std::string profiles() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_profiles;
}

bool set_profiles(const std::string &json) {
    if (json.size() > MAX_PROFILES_JSON) return false;
    cJSON *arr = cJSON_Parse(json.c_str());
    bool ok = cJSON_IsArray(arr);
    cJSON_Delete(arr);
    if (!ok) return false;
    std::lock_guard<std::mutex> l(s_mu);
    s_profiles = json;
    mark(s_dirty_prof);
    ++s_mrev;
    return true;
}

std::string vessel() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_vessel;
}

bool set_vessel(const std::string &json) {
    if (json.size() > MAX_VESSEL_JSON) return false;
    cJSON *o = cJSON_Parse(json.c_str());
    bool ok = cJSON_IsObject(o);
    cJSON_Delete(o);
    if (!ok) return false;
    std::lock_guard<std::mutex> l(s_mu);
    s_vessel = json;
    mark(s_dirty_vessel);
    ++s_mrev;
    return true;
}

uint32_t machine_revision() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_mrev;
}

std::string hostname() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_cfg.hostname.empty() ? DEFAULT_HOSTNAME : s_cfg.hostname;
}

std::string ap_pass() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_cfg.ap_pass.empty() ? s_random_pass : s_cfg.ap_pass;
}

bool en() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_cfg.en;
}

bool sta() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_cfg.sta;
}

std::string tz() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_cfg.tz.empty() ? DEFAULT_TZ : s_cfg.tz;
}

std::string device_id() {
    uint8_t mac[6] = {};
    char id[13] = "";
    if (esp_efuse_mac_get_default(mac) == ESP_OK)
        snprintf(id, sizeof id, "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return id;
}

std::string device_key() {
    static std::mutex mu;
    static char key[23] = "";
    std::lock_guard<std::mutex> l(mu);
    if (key[0]) return key;
    std::string stored = nvs_str(NS, "devkey");
    if (stored.size() == 22) {
        memcpy(key, stored.data(), 22);
        key[22] = 0;
        return key;
    }
    // 128 random bits, base64url without padding (22 chars): fits a Telegram /start payload
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    uint8_t b[18] = {};
    esp_fill_random(b, 16);
    char out[24] = {};
    for (int i = 0, o = 0; i < 18; i += 3) {
        uint32_t v = (uint32_t(b[i]) << 16) | (uint32_t(b[i + 1]) << 8) | b[i + 2];
        out[o++] = A[(v >> 18) & 63];
        out[o++] = A[(v >> 12) & 63];
        out[o++] = A[(v >> 6) & 63];
        out[o++] = A[v & 63];
    }
    out[22] = 0;
    memcpy(key, out, 23);
    if (!nvs_put(NS, "devkey", key)) ESP_LOGW(TAG, "device key not saved");
    return key;
}

void save_now() {
    std::lock_guard<std::mutex> l(s_mu);
    if (s_dirty_cfg) {
        std::string t = to_string(cfg_to_json(s_cfg));
        if (!t.empty() && nvs_put(NS, "cfg", t)) s_dirty_cfg = false;   // never an empty one over the saved settings
    }
    if (s_dirty_wifi) {
        std::string t = wifi_to_string(s_wifi);
        if (!t.empty() && nvs_put(NS, "wifi", t)) s_dirty_wifi = false;
    }
    if (s_dirty_prof && nvs_put(NS, "profiles", s_profiles)) s_dirty_prof = false;
    if (s_dirty_vessel && nvs_put(NS, "vessel", s_vessel)) s_dirty_vessel = false;
}

void tick() {
    {
        std::lock_guard<std::mutex> l(s_mu);
        if (!(s_dirty_cfg || s_dirty_wifi || s_dirty_prof || s_dirty_vessel)) return;
        if (esp_timer_get_time() - s_dirty_at < SAVE_DELAY_US) return;
    }
    save_now();
}

std::string config_json(bool secrets) {
    Config c = get();
    std::string host = hostname();
    cJSON *o = cfg_to_json(c);
    cJSON_AddStringToObject(o, "hostname_effective", host.c_str());
    cJSON_AddBoolToObject(o, "ap_own", !c.ap_pass.empty());   // false: the password changes with the firmware
    if (!secrets) cJSON_DeleteItemFromObject(o, "ap_pass");
    return to_string(o);
}

bool apply_json(const std::string &json) {
    cJSON *o = cJSON_Parse(json.c_str());
    if (!cJSON_IsObject(o)) {
        cJSON_Delete(o);
        return false;
    }
    {
        std::lock_guard<std::mutex> l(s_mu);
        apply(s_cfg, o);
        mark(s_dirty_cfg);
    }
    cJSON_Delete(o);
    return true;
}
}  // namespace settings
