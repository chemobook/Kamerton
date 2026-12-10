// The web server and the firmware update (main/web.cpp) with the settings (main/settings.cpp): the real
// handlers, called as the server calls them.
#include "test.h"
#include <cJSON.h>
#include <tuple>
#include "acq.h"
#include "analysis.h"
#include "bridge.h"
#include "config.h"
#include "log_ring.h"
#include "net.h"
#include "power.h"
#include "safe_boot.h"
#include "sdcard.h"
#include "settings.h"
#include "soundmeter.h"
#include "soundtest.h"
#include "tacho.h"
#include "ui.h"
#include "web.h"
using namespace fake;

// ---------- the rest of the firmware, as far as the server sees it ----------
static std::string called;               // the last command given
static bool s_frozen;
static int s_reloads;
static acq::Status s_acq;
// the files built into the firmware
#define FILE_IN(name, text) asm(".data\n.globl _binary_" name "_start\n_binary_" name "_start: .ascii \"" text "\"\n" \
                                ".globl _binary_" name "_end\n_binary_" name "_end: .byte 0\n.text\n")
FILE_IN("index_html_gz", "PAGE");
FILE_IN("i18n_js_gz", "I18N");
FILE_IN("uplot_js_gz", "JS");
FILE_IN("uplot_css_gz", "CSS");
FILE_IN("icon_png", "PNG");

namespace acq {
Status status(int) { return s_acq; }
uint64_t head(int) { return 16000; }
uint32_t session(int) { return 1; }
float rate(int) { return 1600; }
bool copy(int, uint64_t, int n, float *out, uint32_t) { for (int i = 0; i < n * 3; ++i) out[i] = 0.5f; return true; }
int main_ch() { return 0; }
bool dual() { return false; }
std::string notice() { return ""; }
}  // namespace acq
namespace analysis {
Result latest(bool) { return {}; }
std::vector<uint8_t> spectrum_packet() { return {}; }
uint32_t seq() { return 0; }
void freeze(bool on) { s_frozen = on; }
bool frozen() { return s_frozen; }
void restart() { called = "restart"; }
const char *zone_name(Zone) { return "A"; }
void bg_record(float s) { called = "bg_record " + std::to_string(int(s)); }
void bg_clear() {}
void bg_subtract(bool) {}
BgInfo bg_info() { return {}; }
bool bg_get(std::vector<float> *, float &, float &) { return false; }
bool bg_put(const std::vector<float> line[3], float, float) { called = "bg_put " + std::to_string(line[2].size()); return true; }
}  // namespace analysis
namespace bridge {
State state() { return {}; }
void cal_level() {}
int cal_turn(int) { return 0; }
void zero(float, float) { called = "zero"; }
void unzero() {}
void zero_here() {}
}  // namespace bridge
namespace tacho { bool enabled() { return false; } State state() { return {}; } Test test() { return {}; } }
namespace soundmeter { State state() { return {}; } bool background_toggle() { return false; } }
namespace soundtest { State state() { return {}; } }
namespace power { State state() { return {}; } }
namespace safe_boot { bool safe_mode() { return false; } std::string last_reset() { return "power-on"; } std::string crash_info() { return ""; } }
namespace net {
void reload() { ++s_reloads; }
bool ap_active() { return true; }
std::string ip() { return "192.168.4.1"; }
std::string ssid() { return ""; }
int rssi() { return 0; }
std::string scan_json() { return "[]"; }
}  // namespace net
namespace ui {
void show_func(int f) { called = "func " + std::to_string(f); }
int func() { return 0; }
void snapshot_rows(const std::function<bool(const uint8_t *, int, int, int)> &fn) {
    uint8_t px[5] = {0xFF, 0, 0xE0, 0x1C, 0x03};
    for (int y = 0; y < 2; ++y) fn(px, 5, 2, y);
}
void show_page(int) {}
int page() { return 0; }
bool boot_link() { return false; }
}  // namespace ui
namespace sdcard {
State state() { return NOT_BUILT; }
uint32_t free_mb() { return 0; }
bool use() { return false; }
void release() {}
bool rec_start(std::string &e) { e = "no SD card"; return false; }
void rec_stop() {}
bool recording() { return false; }
int rec_seconds() { return 0; }
}  // namespace sdcard
namespace log_ring { std::string dump() { return "log"; } }

// ---------- calling it ----------
static void boot() {
    static bool started = false;
    if (!started) {
        cJSON_Hooks h{[](size_t n) -> void * { return fake_alloc(n); }, free};
        cJSON_InitHooks(&h);
        web::start();
        started = true;
    }
    settings::load();
}
static void client(const std::string &body = "") { Http h; h.headers = http.headers; h.local = http.local; h.peer = http.peer; h.body = body; http = h; }
static int fail_at = 0;                  // run out of memory at this allocation of the next call
// Returns the answer's status; 0 = the connection was dropped.
static int call(int method, const std::string &uri) {
    boot();
    httpd_req_t r = {};
    r.method = method;
    snprintf(r.uri, sizeof r.uri, "%s", uri.c_str());
    r.content_len = http.body.size();
    std::string path = uri.substr(0, uri.find('?'));
    for (auto &u : routes)
        if (path == u.uri && int(u.method) == method) {
            r.user_ctx = u.user_ctx;
            alloc_fail = fail_at;
            esp_err_t e = u.handler(&r);
            fail_at = alloc_fail;
            alloc_fail = 0;
            return e == ESP_OK || http.status >= 400 ? http.status : 0;
        }
    not_found(&r, HTTPD_404_NOT_FOUND);
    return http.status;
}
static int get(const std::string &uri) { client(); return call(HTTP_GET, uri); }
static int post(const std::string &uri, const std::string &body) { client(body); return call(HTTP_POST, uri); }
static std::string image(size_t n, const std::string &mark, size_t at = 5000) {
    std::string s(n, '\x5A');
    s[0] = '\xE9';
    if (!mark.empty()) s.replace(at, mark.size(), mark);
    return s;
}
static const std::string OWN = BOARD_MARK, OTHER = "KMTN-BOARD=SomethingElse;";

// ---------- network server ----------
TEST("server: the page and its files, packed") {
    CHECK(get("/") == 200 && http.out.substr(0, 4) == "PAGE" && http.out_headers["Content-Encoding"] == "gzip");
    CHECK(http.type.find("text/html") == 0);
    for (const char *p : {"/i18n.js", "/uplot.js", "/uplot.css", "/icon.png", "/manifest.json"}) CHECK(get(p) == 200 && !http.out.empty());
}
TEST("server: the state is JSON with version, model and sensors") {
    CHECK(get("/api/state") == 200);
    cJSON *j = cJSON_Parse(http.out.c_str());
    CHECK(cJSON_IsObject(j));
    cJSON *v = cJSON_GetObjectItem(j, "version"), *m = cJSON_GetObjectItem(j, "model");
    CHECK(cJSON_IsString(v) && !strcmp(v->valuestring, VIBRO_VERSION));
    CHECK(cJSON_IsString(m) && !strcmp(m->valuestring, BOARD_MODEL));
    CHECK(cJSON_IsObject(cJSON_GetObjectItem(cJSON_GetObjectItem(j, "sensors"), "ext")));
    cJSON_Delete(j);
}
TEST("server: an unknown address leads to the page (captive portal), at the address the phone used") {
    CHECK(get("/generate_204") == 302 && http.out_headers["Location"] == "http://192.168.4.1/");
    http.local = "10.0.0.7";
    CHECK(get("/hotspot-detect.html") == 302 && http.out_headers["Location"] == "http://10.0.0.7/");
}
TEST("server: settings are saved; values out of range are limited, nonsense is ignored") {
    CHECK(post("/api/config", "{\"range_g\":8,\"averages\":9999,\"f_lo\":\"x\",\"pin_cs\":99,\"fft_n\":1000}") == 200);
    Config c = settings::get();
    CHECK(c.range_g == 8 && c.averages == 32 && c.f_lo == 10 && c.pin_cs == cfg::LIS_CS && c.fft_n == cfg::DEFAULT_FFT);
    CHECK(nvs["vibro/cfg"].find("\"range_g\":8") != std::string::npos);
}
TEST("server: broken or oversized requests are refused and change nothing") {
    boot();
    auto before = settings::config_json();
    CHECK(post("/api/config", "{\"range_g\":") == 400);
    CHECK(post("/api/config", "[]") == 400);
    CHECK(post("/api/config", std::string(2049, ' ')) == 400);
    CHECK(post("/api/wifi", "{}") == 400);
    CHECK(post("/api/profiles", "{}") == 400);
    CHECK(post("/api/profiles", "[\"" + std::string(4000, 'x') + "\"]") == 400);
    CHECK(post("/api/vessel", "[]") == 400);
    CHECK(post("/api/control", "") == 400);
    CHECK(post("/api/control", "{\"action\":\"nope\"}") == 400);
    CHECK(settings::config_json() == before);
}
TEST("server: a body that breaks off is dropped") {
    client("{\"range_g\":16}");
    http.cut = 5;
    CHECK(call(HTTP_POST, "/api/config") == 400);
}
TEST("server: commands reach the device") {
    CHECK(post("/api/control", "{\"action\":\"func\",\"seconds\":2}") == 200 && called == "func 2");
    CHECK(post("/api/control", "{\"action\":\"bg_record\",\"seconds\":20}") == 200 && called == "bg_record 20");
    CHECK(post("/api/control", "{\"action\":\"freeze\"}") == 200 && s_frozen);
    CHECK(post("/api/control", "{\"action\":\"run\"}") == 200 && !s_frozen);
    called.clear();
    CHECK(post("/api/control", "{\"action\":\"bridge_zero\"}") == 400 && called.empty());   // no data yet
}
TEST("server: Wi-Fi networks: passwords are never sent back, an old one is kept, bad entries are skipped") {
    CHECK(post("/api/wifi", "[{\"ssid\":\"ship\",\"pass\":\"secret-77\"},{\"ssid\":\"\"},{\"ssid\":\"" + std::string(33, 'a') + "\"}]") == 200);
    CHECK(settings::wifi().size() == 1);
    CHECK(get("/api/wifi") == 200 && http.out.find("secret-77") == std::string::npos && http.out.find("ship") != std::string::npos);
    CHECK(post("/api/wifi", "[{\"ssid\":\"ship\",\"pass\":null}]") == 200 && settings::wifi()[0].pass == "secret-77");
    std::string many = "[";
    for (int i = 0; i < 30; ++i) many += (i ? ",{\"ssid\":\"n" : "{\"ssid\":\"n") + std::to_string(i) + "\",\"pass\":\"\"}";
    CHECK(post("/api/wifi", many + "]") == 200 && settings::wifi().size() == 10);
}
TEST("server: a stored background must match its size") {
    std::string b("B\x03\x04\x00", 4);
    b.resize(16 + 4 * 12, '\0');
    CHECK(post("/api/background", b) == 200 && called == "bg_put 4");
    CHECK(post("/api/background", b + "x") == 400);
    CHECK(post("/api/background", std::string("B\x03\xff\xff", 4) + std::string(20, '\0')) == 400);
    CHECK(get("/api/background") == 204);
}
TEST("server: the raw signal as CSV; refused without a sensor") {
    s_acq = {};
    CHECK(get("/api/capture.csv?s=1") == 400);
    s_acq.running = true;
    s_acq.info.name = "test";
    CHECK(get("/api/capture.csv?s=1") == 200);
    size_t lines = 0;
    for (char c : http.out) lines += c == '\n';
    CHECK(lines == 1602);                       // two lines of header + 1600 samples
    CHECK(get("/api/capture.csv?s=1") == 200);  // and the next one is not "busy"
    CHECK(get("/api/spectrum.csv") == 400);     // nothing measured yet
}
TEST("server: the screen as a picture") {
    CHECK(get("/api/screen.bmp") == 200 && http.out.size() == 54 + 2 * 16 && http.out.substr(0, 2) == "BM");
}
TEST("server: out of memory at any moment drops the request; nothing is lost, the device lives on") {
    for (auto [method, uri, body] : {std::tuple<int, std::string, std::string>{HTTP_GET, "/api/state", ""},
                                     {HTTP_GET, "/api/config", ""}, {HTTP_GET, "/api/wifi", ""},
                                     {HTTP_POST, "/api/wifi", "[{\"ssid\":\"a-long-network-name-1\",\"pass\":\"a-long-password-123\"}]"},
                                     {HTTP_POST, "/api/control", "{\"action\":\"a-very-long-unknown-command-name\"}"},
                                     {HTTP_POST, "/api/config", "{\"tz\":\"a-long-time-zone-name-here\"}"}}) {
        client(body);
        call(method, uri);                       // once for whatever is made on first use
        bool answered = false;
        for (int n = 1; n < 400 && !answered; ++n) {
            client(body);
            fail_at = n;                         // the n-th allocation fails, cJSON's included
            call(method, uri);
            answered = fail_at > 0;              // never came to the n-th
            fail_at = 0;
        }
        CHECK(answered);
    }
    CHECK(get("/api/state") == 200);
}
TEST("server: a live stream takes short words only") {
    boot();
    for (auto &u : routes) if (u.is_websocket) {
        httpd_req_t r = {};
        strcpy(r.uri, "/ws");
        r.user_ctx = u.user_ctx;
        r.method = 0;                           // a frame, not the handshake
        ws_in = "spec0";
        CHECK(u.handler(&r) == ESP_OK && web::clients() == 1);
        ws_in = std::string(5000, 'x');
        CHECK(u.handler(&r) == ESP_FAIL);
    }
}

// ---------- firmware update ----------
TEST("update: a good image is written byte for byte, then the device restarts into it") {
    std::string img = image(300000, OWN);
    CHECK(post("/api/ota", img) == 200);
    CHECK(std::string(ota.flash.begin(), ota.flash.end()) == img);
    CHECK(ota.ended && ota.boot_switched && restart_asked);
    CHECK(wifi_ps == WIFI_PS_MIN_MODEM);       // the radio may sleep again
}
TEST("update: firmware of another device is refused, wherever its mark is") {
    for (size_t at : {size_t(200), size_t(1436 - 5), size_t(4096 - 12), size_t(299000)}) {
        fresh();
        CHECK(post("/api/ota", image(300000, OTHER, at)) == 400);
        CHECK(ota.aborted && !ota.boot_switched && !restart_asked);
    }
}
TEST("update: an image without a mark (older firmware) is accepted, a broken mark is not a mark") {
    CHECK(post("/api/ota", image(300000, "")) == 200 && ota.boot_switched);
    fresh();
    CHECK(post("/api/ota", image(300000, "KMTN-BOKMTN-BOARD=" + std::string(60, 'x') + OWN)) == 200 && ota.boot_switched);
}
TEST("update: files of a wrong size are not even started") {
    CHECK(post("/api/ota", image(99999, OWN)) == 400 && !ota.begun);
    ota.slot = 200000;
    CHECK(post("/api/ota", image(200001, OWN)) == 400 && !ota.begun);
}
TEST("update: the link breaks off: the old firmware stays, measuring goes on") {
    s_frozen = false;
    client(image(300000, OWN));
    http.cut = 100000;
    CHECK(call(HTTP_POST, "/api/ota") == 400);
    CHECK(ota.aborted && !ota.boot_switched && !restart_asked && !s_frozen && wifi_ps == WIFI_PS_MIN_MODEM);
}
TEST("update: the phone falls silent: the server gives up instead of hanging") {
    client(image(300000, OWN));
    http.cut = 100000;
    http.cut_code = HTTPD_SOCK_ERR_TIMEOUT;
    CHECK(call(HTTP_POST, "/api/ota") == 400);
    CHECK(http.silent <= 3 && ota.aborted && !ota.boot_switched);
}
TEST("update: one pause in the upload is forgiven") {
    client(image(300000, OWN));
    http.timeouts = 1;
    CHECK(call(HTTP_POST, "/api/ota") == 200 && ota.boot_switched);
}
TEST("update: flash errors and a damaged image leave the old firmware in charge") {
    ota.begin = ESP_FAIL;
    CHECK(post("/api/ota", image(300000, OWN)) == 400 && !ota.boot_switched);
    fresh();
    ota.write = ESP_FAIL;
    CHECK(post("/api/ota", image(300000, OWN)) == 400 && ota.aborted && !ota.boot_switched);
    fresh();
    ota.end = ESP_ERR_OTA_VALIDATE_FAILED;
    CHECK(post("/api/ota", image(300000, OWN)) == 400 && !ota.boot_switched && !restart_asked);
}
TEST("update: during the first seconds of a new firmware it is confirmed first") {
    ota.pending = true;
    CHECK(post("/api/ota", image(300000, OWN)) == 200 && ota.marked_valid);
}
