// The web server and the firmware update (main/web.cpp) with the settings (main/settings.cpp): the real
// handlers, called as the server calls them.
#include "test.h"
#include "netscan.h"
#include <cJSON.h>
#include <tuple>
#include "acq.h"
#include "analysis.h"
#include "bridge.h"
#include "bridge_mode.h"
#include "config.h"
#include "guide.h"
#include "log_ring.h"
#include "net.h"
#include "power.h"
#include "safe_boot.h"
#include "sdcard.h"
#include "settings.h"
#include "mag.h"
#include "history.h"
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
namespace history {   // a made-up history: record i of the newest n holds the byte i + 1 (a record of nothing before the third)
bool ready() { return true; }
bool tracking(int f) { return f == 2; }
size_t record_size(int f) { return f == MAG ? 19 : f == VIB ? 7 : f == SND ? size_t(2 + NBANDS) : 0; }
bool pack(int f, int n, int first, int count, uint8_t *out) {
    if (f < 0 || f > 2 || first + count > n) return false;
    for (int i = 0; i < count; ++i) { memset(out + size_t(i) * record_size(f), 0, record_size(f)); out[size_t(i) * record_size(f)] = first + i < 2 ? 0 : 1; }
    return true;
}
}
namespace tacho { bool enabled() { return false; } State state(bool) { return {}; } Test test() { return {}; } }
namespace soundmeter { State state() { return {}; } bool background_toggle() { return false; } void fine_want() {} void fine_rate(int) {} int fine_lines() { return 511; } int fine_pending(uint32_t) { return 0; } int fine(uint8_t *, uint32_t &, int &, int) { return 0; }  void set_gain(int) {} void hold_gain(bool) {} }
namespace soundtest { State state() { return {}; } }
namespace mag {
bool enabled() { return false; }
State state() { return {}; }
void zero() {}
bool zeroed() { return false; }
bool rec_toggle() { return false; }
bool rec_running() { return false; }
std::string rec_csv_head() { return ""; }
int rec_csv_rows(std::string &, uint32_t &, int) { return 0; }
}
#include "records.h"
namespace records {   // in memory, with the real choice of the record that makes room (records_core.h)
static std::vector<Rec> s_kept;
void begin() {}
uint32_t boot_id() { return 777; }
int list(Rec *out, int max) { int n = 0; for (auto it = s_kept.rbegin(); it != s_kept.rend() && n < max; ++it) out[n++] = *it; return n; }
bool save(const meas::State &m, bool zeroed) {
    if (m.step != meas::DONE) return false;
    Rec r; r.id = s_kept.empty() ? 1 : s_kept.back().id + 1; r.sensor = uint8_t(m.sensor); r.value = m.value; r.flags = zeroed ? F_ZEROED : 0;
    if (int(s_kept.size()) >= MAX) s_kept.erase(s_kept.begin() + victim(s_kept.data(), int(s_kept.size())));
    s_kept.push_back(r);
    return true;
}
bool remove(uint32_t id) { for (size_t i = 0; i < s_kept.size(); ++i) if (s_kept[i].id == id) { s_kept.erase(s_kept.begin() + i); return true; } return false; }
bool mark_added(uint32_t id) { for (auto &r : s_kept) if (r.id == id) { r.flags |= F_ADDED; return true; } return false; }
}
namespace power { State state() { return {}; } }
namespace idle { static int64_t g_time = 0; void set_time(int64_t t) { g_time = t; } void touch() {} void keepalive() {} bool active() { return false; } float chip_c() { return 41.5f; } }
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
void show_func(int f, bool) { called = "func " + std::to_string(f); }
int func() { return 0; }
void snapshot_rows(const std::function<bool(const uint8_t *, int, int, int)> &fn) {
    uint8_t px[5] = {0xFF, 0, 0xE0, 0x1C, 0x03};
    for (int y = 0; y < 2; ++y) fn(px, 5, 2, y);
}
void show_page(int) {}
void bridge_mode(bool on) { called = on ? "bridge on" : "bridge off"; bridge::set_mode(on); }
int page() { return 0; }
bool boot_link() { return false; }
}  // namespace ui
namespace sdcard {
State state() { return NOT_BUILT; }
uint32_t free_mb() { return 0; }
bool use() { return false; }
void release() {}
bool rec_start(std::string &e, bool) { e = "no SD card"; return false; }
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
struct TJ { cJSON *p; explicit TJ(cJSON *q) : p(q) {} ~TJ() { cJSON_Delete(p); } operator cJSON *() const { return p; } };
TEST("server: the manual measurements of the stick: list, mark added, delete; the full ten replace one already added first, then the oldest") {
    using namespace records;
    s_kept.clear();
    meas::State m; m.step = meas::DONE; m.sensor = meas::SND; m.value = 41.5f;
    for (int i = 0; i < MAX; ++i) { m.value = 40.0f + i; CHECK(save(m, false)); }
    CHECK(get("/api/records") == 200);
    TJ j(cJSON_Parse(http.out.c_str()));
    cJSON *l = cJSON_GetObjectItem(j, "list");
    CHECK(cJSON_GetArraySize(l) == MAX && cJSON_GetObjectItem(cJSON_GetArrayItem(l, 0), "id")->valueint == MAX);   // newest first
    CHECK(cJSON_GetObjectItem(j, "boot")->valueint == 777 && !strcmp(cJSON_GetObjectItem(cJSON_GetArrayItem(l, 0), "unit")->valuestring, "dB(A)"));
    CHECK(post("/api/control", "{\"action\":\"rec_added\",\"id\":5}") == 200);
    CHECK(post("/api/control", "{\"action\":\"rec_delete\",\"id\":99}") == 400 && post("/api/control", "{\"action\":\"rec_delete\"}") == 400);
    m.value = 99; CHECK(save(m, true));            // eleven: the added one (id 5) goes, not the oldest (id 1)
    get("/api/records"); TJ j2(cJSON_Parse(http.out.c_str()));
    bool has1 = false, has5 = false;
    cJSON *e; cJSON_ArrayForEach(e, cJSON_GetObjectItem(j2, "list")) { int id = cJSON_GetObjectItem(e, "id")->valueint; has1 |= id == 1; has5 |= id == 5; }
    CHECK(has1 && !has5);
    m.value = 100; CHECK(save(m, false));          // none added now: the oldest goes
    get("/api/records"); TJ j3(cJSON_Parse(http.out.c_str()));
    has1 = false; cJSON_ArrayForEach(e, cJSON_GetObjectItem(j3, "list")) has1 |= cJSON_GetObjectItem(e, "id")->valueint == 1;
    CHECK(!has1);
    CHECK(post("/api/control", "{\"action\":\"rec_delete\",\"id\":2}") == 200 && s_kept.size() == size_t(MAX - 1));
    s_kept.clear(); m.sensor = meas::VIB; m.value = 0.07f; CHECK(save(m, false));
    get("/api/records"); TJ j4(cJSON_Parse(http.out.c_str()));
    cJSON *ax = cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(j4, "list"), 0), "axes");
    CHECK(cJSON_GetArraySize(ax) == 3 && cJSON_IsObject(cJSON_GetArrayItem(ax, 0)) && cJSON_GetObjectItem(cJSON_GetArrayItem(ax, 0), "v"));   // the page reads axes[i].v
    s_kept.resize(MAX - 1);
    Rec a, b; uint8_t raw[sizeof(Rec)]; a.value = 3.5f; a.id = 4; memcpy(raw, &a, sizeof raw);
    CHECK(decode(raw, sizeof raw, b) && b.value == 3.5f && !decode(raw, sizeof raw - 1, b));
    raw[0] = 0; CHECK(!decode(raw, sizeof raw, b));   // another layout is dropped
}
TEST("server: /api/history sends the seconds for the graphs in pieces, with a header the page reads") {
    CHECK(get("/api/history?f=2&n=100") == 200);
    CHECK(http.out.size() == 8 + 100 * 60 && http.out[0] == 'H' && http.out[1] == 2);
    CHECK(uint8_t(http.out[2]) == 100 && uint8_t(http.out[4]) == 60 && http.out[5] == 0);   // n, record size
    CHECK(http.out[8] == 0 && http.out[8 + 60 * 2] == 1);                                     // the first two seconds: no data
    CHECK(uint8_t(http.out[6]) == 1);   // the stick is on this function (the fake)
    CHECK(get("/api/history?f=0&n=600") == 200 && http.out.size() == 8 + 600 * 19 && http.out[6] == 0);   // not on it: the page is told
    CHECK(get("/api/history?f=1&n=3") == 200 && http.out.size() == 8 + 3 * 7);
    CHECK(get("/api/history?f=9") == 204);                                                    // nothing kept for that function
    CHECK(get("/api/history") == 204);
}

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
TEST("server: standby settings: tips and time (default) or only the time; the old settings are gone; nonsense is ignored") {
    boot();
    CHECK(settings::get().idle_tips);
    CHECK(post("/api/config", "{\"idle_tips\":false,\"idle_min\":5,\"idle_deep\":false}") == 200);
    CHECK(!settings::get().idle_tips);
    auto j = settings::config_json(true);
    CHECK(j.find("\"idle_tips\":false") != std::string::npos && j.find("idle_min") == std::string::npos && j.find("idle_deep") == std::string::npos);
    CHECK(post("/api/config", "{\"idle_tips\":\"no\"}") == 200 && !settings::get().idle_tips);
    CHECK(post("/api/config", "{\"idle_tips\":true}") == 200 && settings::get().idle_tips);
}
TEST("server: broken or oversized requests are refused and change nothing") {
    boot();
    auto before = settings::config_json(true);
    CHECK(post("/api/config", "{\"range_g\":") == 400);
    CHECK(post("/api/config", "[]") == 400);
    CHECK(post("/api/config", std::string(2049, ' ')) == 400);
    CHECK(post("/api/wifi", "{}") == 400);
    CHECK(post("/api/profiles", "{}") == 400);
    CHECK(post("/api/profiles", "[\"" + std::string(4000, 'x') + "\"]") == 400);
    CHECK(post("/api/vessel", "[]") == 400);
    CHECK(post("/api/ping", "") == 200 && post("/api/wake", "") == 200);
    CHECK(post("/api/time", "{\"t\":1800000000}") == 200 && idle::g_time == 1800000000);
    CHECK(post("/api/time", "{\"t\":5}") == 400 && post("/api/time", "nonsense") == 400 && post("/api/time", "{}") == 400 && idle::g_time == 1800000000);
    CHECK(post("/api/ping", "{\"t\":1800000100}") == 200 && idle::g_time == 1800000100);
    CHECK(post("/api/ping", "{\"t\":-1}") == 200 && idle::g_time == 1800000100);
    CHECK(post("/api/control", "") == 400);
    CHECK(post("/api/control", "{\"action\":\"nope\"}") == 400);
    CHECK(settings::config_json(true) == before);
}
TEST("server: a body that breaks off is dropped") {
    client("{\"range_g\":16}");
    http.cut = 5;
    CHECK(call(HTTP_POST, "/api/config") == 400);
}
TEST("server: commands reach the device") {
    CHECK(post("/api/control", "{\"action\":\"func\",\"seconds\":2}") == 200 && called == "func 2");
    if (board::HAS_VIBRO) {   // a countdown is not given up for a page on a phone that switches the screen
        guide::cancel(), guide::reset();
        CHECK(guide::choose(guide::O_HORIZ, 1) && guide::choose(guide::O_GO, 1) && guide::state().step == guide::COUNT);
        called.clear();
        CHECK(post("/api/control", "{\"action\":\"func\",\"seconds\":7}") == 400 && called.empty());
        CHECK(post("/api/control", "{\"action\":\"page\",\"seconds\":23}") == 400 && called.empty());
        CHECK(post("/api/control", "{\"action\":\"guide_cancel\"}") == 200);
        CHECK(post("/api/control", "{\"action\":\"func\",\"seconds\":2}") == 200 && called == "func 2");
        guide::reset();
    }
    CHECK(post("/api/control", "{\"action\":\"bg_record\",\"seconds\":20}") == 200 && called == "bg_record 20");
    CHECK(post("/api/control", "{\"action\":\"freeze\"}") == 200 && s_frozen);
    CHECK(post("/api/control", "{\"action\":\"run\"}") == 200 && !s_frozen);
    called.clear();
    CHECK(post("/api/control", "{\"action\":\"bridge_zero\"}") == 400 && called.empty());   // no data yet
    CHECK(post("/api/control", "{\"action\":\"bridge_mode\",\"seconds\":1}") == (board::CARDPUTER ? 400 : 200));   // only the stick has the Bridge mode
    if (!board::CARDPUTER) {
        CHECK(called == "bridge on" && bridge::mode());
        CHECK(post("/api/control", "{\"action\":\"bridge_mode\",\"seconds\":0}") == 200 && called == "bridge off" && !bridge::mode());
    }
    called.clear();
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
    if (!board::HAS_VIBRO) {                    // the Cardputer: no vibration meter
        CHECK(get("/api/capture.csv?s=1") == 400);
        return;
    }
    CHECK(get("/api/capture.csv?s=1") == 200);
    size_t lines = 0;
    for (char c : http.out) lines += c == '\n';
    CHECK(lines == 1602);                       // two lines of header + 1600 samples
    CHECK(get("/api/capture.csv?s=1") == 200);  // and the next one is not "busy"
    CHECK(get("/api/spectrum.csv") == 400);     // nothing measured yet
}
TEST("server: the vibration meter is off on the Cardputer, and the page is told so") {
    static_assert(board::HAS_VIBRO == !board::CARDPUTER);
    CHECK(get("/api/state") == 200);
    cJSON *j = cJSON_Parse(http.out.c_str());
    CHECK(cJSON_IsTrue(cJSON_GetObjectItem(j, "vibro")) == board::HAS_VIBRO);
    CHECK((cJSON_GetObjectItem(j, "bg") != nullptr) == board::HAS_VIBRO);
    cJSON_Delete(j);
    CHECK(get("/api/spectrum.csv") == 400);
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
        for (int n = 1; n < 800 && !answered; ++n) {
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

TEST("server: live pages: the Cardputer feeds two at a time, the stick more") {
    boot();
    for (auto &u : routes) if (u.is_websocket) {
        httpd_req_t r = {};
        strcpy(r.uri, "/ws");
        r.user_ctx = u.user_ctx;
        r.method = HTTP_GET;                    // the handshake
        for (int fd = 50; fd < 54; ++fd) {
            http.fd = fd;
            esp_err_t e = u.handler(&r);
            CHECK(e == (board::HAS_PSRAM || fd < 52 ? ESP_OK : ESP_FAIL));
        }
        // The page that did not fit is told so before it is closed (the page then says "too many pages" and waits 10 s).
        if (!board::HAS_PSRAM) {
            ws_sent.clear();
            http.fd = 60;
            CHECK(u.handler(&r) == ESP_FAIL);
            CHECK(ws_sent.size() == 1 && ws_sent[0] == "{\"t\":\"busy\",\"max\":2}");
            r.method = 0;                      // the same through its first word
            http.fd = 61;
            ws_in = "hi";
            CHECK(u.handler(&r) == ESP_FAIL && ws_sent.size() == 2);
        }
        CHECK(web::clients() == (board::HAS_PSRAM ? 4 : 2));
    }
}

namespace netscan { extern int g_requests; extern bool g_mon; }
TEST("server: the Network mode only on the Cardputer; the active search only on request") {
    netscan::g_requests = 0;
    if (netscan::AVAILABLE) {
        CHECK(get("/api/net") == 200);
        cJSON *j = cJSON_Parse(http.out.c_str());
        CHECK(j && cJSON_IsObject(cJSON_GetObjectItem(j, "wifi")));
        cJSON_Delete(j);
        CHECK(netscan::g_requests == 0);       // looking at the results starts nothing
        CHECK(post("/api/net", "{\"action\":\"hosts\"}") == 200 && netscan::g_requests == 1);
        CHECK(post("/api/net", "{\"action\":\"nope\"}") == 400 && netscan::g_requests == 1);
        CHECK(post("/api/net", "{\"action\":\"ports\"}") == 200 && netscan::g_requests == 2);
        CHECK(post("/api/net", "{\"action\":\"known\",\"mac\":\"AA:BB:CC:DD:EE:FF\"}") == 200);
        CHECK(post("/api/net", "{\"action\":\"stop\"}") == 200 && netscan::g_requests == 2);
        CHECK(post("/api/net", "{\"action\":\"monitor\",\"on\":true}") == 200 && !netscan::g_mon);   // not joined
    } else {
        CHECK(get("/api/net") == 400);
        CHECK(post("/api/net", "{\"action\":\"wifi\"}") == 400 && netscan::g_requests == 0);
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
    CHECK(http.silent <= 7 && ota.aborted && !ota.boot_switched);
}
TEST("a small request whose sender falls silent is dropped instead of holding the server task for ever") {
    client("{\"action\":\"func\",\"seconds\":0}");
    http.cut = 5;
    http.cut_code = HTTPD_SOCK_ERR_TIMEOUT;
    CHECK(call(HTTP_POST, "/api/control") == 400);
    CHECK(http.silent <= 3);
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
TEST("update: an image the bootloader rejected is reported, also when it has the version that runs now") {
    fresh();
    ota.refused = "0.3.7";
    CHECK(get("/api/state") == 200);
    cJSON *j = cJSON_Parse(http.out.c_str());
    cJSON *u = cJSON_GetObjectItem(j, "upd_failed");
    CHECK(cJSON_IsString(u) && !strcmp(u->valuestring, "0.3.7"));
    cJSON_Delete(j);
    ota.refused = VIBRO_VERSION;                     // manual reinstall of this same version, rolled back
    CHECK(get("/api/state") == 200);
    j = cJSON_Parse(http.out.c_str());
    u = cJSON_GetObjectItem(j, "upd_failed");
    CHECK(cJSON_IsString(u) && !strcmp(u->valuestring, VIBRO_VERSION));
    cJSON_Delete(j);
    ota.refused = "";                                // nothing rejected, or the mark was cleared by a later update
    CHECK(get("/api/state") == 200 && http.out.find("upd_failed") == std::string::npos);
}
TEST("update: during the first seconds of a new firmware it is confirmed first") {
    ota.pending = true;
    CHECK(post("/api/ota", image(300000, OWN)) == 200 && ota.marked_valid);
}

// ---------- the password and the protected operations ----------
static std::string field(const std::string &json, const char *name) {
    cJSON *j = cJSON_Parse(json.c_str()), *v = cJSON_GetObjectItem(j, name);
    std::string s = cJSON_IsString(v) ? v->valuestring : "";
    cJSON_Delete(j);
    return s;
}
static void from_lan() { http = {}; http.local = "192.168.1.50"; http.peer = "192.168.1.20"; http.headers["Host"] = "192.168.1.50"; }
// Logs in as the page does; returns the status. The browser's part, the cookie, goes into http.headers.
static int login(const std::string &pass) {
    get("/api/auth");
    std::string text = "kamerton:" + field(http.out, "nonce"), mac;
    uint8_t m[32];
    mbedtls_md_hmac(nullptr, reinterpret_cast<const uint8_t *>(pass.data()), pass.size(), reinterpret_cast<const uint8_t *>(text.data()), text.size(), m);
    char h[3];
    for (uint8_t b : m) { snprintf(h, sizeof h, "%02x", b); mac += h; }
    int st = post("/api/login", "{\"mac\":\"" + mac + "\"}");
    if (http.out_headers.count("Set-Cookie")) {
        std::string c = http.out_headers["Set-Cookie"];
        http.headers["Cookie"] = c.substr(0, c.find(';'));
    }
    return st;
}
TEST("password: 8 random characters for each firmware, kept until the next one") {
    settings::load();
    std::string a = settings::ap_pass();
    CHECK(a.size() == 8 && a.find_first_not_of("abcdefghjkmnpqrstuvwxyz23456789") == std::string::npos);
    settings::load();
    CHECK(settings::ap_pass() == a);                 // a restart
    firmware = "bbbb22223";
    settings::load();
    std::string b = settings::ap_pass();
    CHECK(b.size() == 8 && b != a);                  // another firmware
    nvs.clear();
    settings::load();
    CHECK(settings::ap_pass() != b && settings::ap_pass().size() == 8);
}
TEST("password: the user's own one wins and stays with a new firmware; 12345678 and short ones are refused") {
    CHECK(post("/api/config", "{\"ap_pass\":\"my own pass\"}") == 200 && settings::ap_pass() == "my own pass");
    firmware = "cccc33334";
    settings::load();
    CHECK(settings::ap_pass() == "my own pass");
    for (const char *p : {"12345678", "short", ""}) {
        CHECK(post("/api/config", std::string("{\"ap_pass\":\"") + p + "\"}") == 200);
        CHECK(settings::ap_pass().size() == 8 && settings::ap_pass() != "12345678");
    }
    nvs["vibro/cfg"] = "{\"ap_pass\":\"12345678\"}";      // saved by an old firmware
    settings::load();
    CHECK(settings::ap_pass().size() == 8 && settings::ap_pass() != "12345678");
}
TEST("access: through another Wi-Fi only the measurements, everything else wants the password") {
    from_lan();
    for (const char *p : {"/", "/api/state", "/api/config", "/api/profiles", "/api/vessel"}) CHECK(get(p) == 200);
    get("/api/state");
    CHECK(http.out.find("device_key") == std::string::npos && http.out.find("\"auth\":false") != std::string::npos);
    get("/api/config");
    CHECK(http.out.find("ap_pass") == std::string::npos);
    for (const char *p : {"/api/wifi", "/api/scan", "/api/log", "/api/screen.bmp"}) CHECK(get(p) == 401);
    int posts = 0;
    for (auto &u : routes)
        if (u.method == HTTP_POST && strcmp(u.uri, "/api/login")) { CHECK(post(u.uri, "{}") == 401); ++posts; }
    CHECK(posts >= 7);
    called = "";
    CHECK(post("/api/control", "{\"action\":\"restart\"}") == 401 && called.empty());
    from_lan();
    client(image(40000, OWN));
    CHECK(call(HTTP_POST, "/api/ota") == 401 && !ota.begun && !restart_asked && http.pos == 0);
}
TEST("access: a login with the password opens it, a new password ends the login") {
    from_lan();
    settings::load();
    CHECK(login("wrong-password") == 401 && !http.headers.count("Cookie"));
    CHECK(login(settings::ap_pass()) == 200 && http.out.find("ok") != std::string::npos);
    CHECK(http.out_headers["Set-Cookie"].find("HttpOnly") != std::string::npos && http.out_headers["Set-Cookie"].find("SameSite=Strict") != std::string::npos);
    CHECK(http.out_headers["Set-Cookie"].find(settings::ap_pass()) == std::string::npos);
    CHECK(get("/api/wifi") == 200 && post("/api/control", "{\"action\":\"restart\"}") == 200);
    get("/api/state");
    CHECK(http.out.find("device_key") != std::string::npos);
    std::string good = http.headers["Cookie"];
    http.headers["Cookie"] = "a=b; " + good + "; c=d";
    CHECK(get("/api/wifi") == 200);
    for (std::string bad : {std::string("kamerton="), good + "0", good.substr(0, good.size() - 1), std::string("xkamerton=1")}) {
        http.headers["Cookie"] = bad;
        CHECK(get("/api/wifi") == 401);
    }
    http.headers["Cookie"] = good;
    CHECK(post("/api/config", "{\"ap_pass\":\"another one\"}") == 200);
    CHECK(get("/api/wifi") == 401);
}
TEST("access: an answer works once; five wrong passwords close the door for 30 seconds") {
    from_lan();
    settings::load();
    get("/api/auth");
    CHECK(login(settings::ap_pass()) == 200);
    std::string said = http.body;
    CHECK(post("/api/login", said) == 401);          // heard on the air and sent again
    CHECK(login(settings::ap_pass()) == 200);
    for (const char *b : {"", "{}", "{\"mac\":5}", "{\"mac\":\"\"}", "not json"}) CHECK(post("/api/login", b) == 401);
    CHECK(login(settings::ap_pass()) == 429);
    now_us += 31000000;
    CHECK(login(settings::ap_pass()) == 200);
    CHECK(post("/api/login", std::string(500, 'x')) == 400);
}
TEST("access: other web sites cannot command the device through the user's browser") {
    http.headers.erase("X-Kamerton");
    called = "";
    CHECK(post("/api/control", "{\"action\":\"restart\"}") == 403 && called.empty());      // a form on another site
    http.headers["X-Kamerton"] = "1";
    http.headers["Host"] = "evil.example.com";        // a name that points at the device
    CHECK(get("/api/state") == 403 && post("/api/control", "{\"action\":\"restart\"}") == 403 && called.empty());
    for (const char *h : {"kamerton.local", "Kamerton.local:80", "192.168.4.1", "192.168.4.1:80", "kamerton", "kamerton.lan"}) {
        http.headers["Host"] = h;
        CHECK(get("/api/state") == 200);
    }
    for (const char *h : {"", "kamerton.evil.com", "1.2.3.4.evil.com", "localhost"}) {
        http.headers["Host"] = h;
        CHECK(get("/api/state") == 403);
    }
}
TEST("access: only the own network counts as the own network") {
    http.peer = "192.168.1.20";                       // reached the own address from another Wi-Fi
    CHECK(get("/api/wifi") == 401);
    http.peer = "192.168.4.3";
    CHECK(get("/api/wifi") == 200);
    http.local = "192.168.1.50";
    CHECK(get("/api/wifi") == 401);
}
