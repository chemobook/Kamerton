#include "web.h"

#include <M5Unified.h>
#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <lwip/sockets.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cctype>
#include <dirent.h>
#include <sys/stat.h>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <vector>

#include "idle.h"
#include "ws_gate.h"
#include "acq.h"
#include "analysis.h"
#include "bus.h"
#include "config.h"
#include "log_ring.h"
#include "tacho.h"
#include "bridge.h"
#include "bridge_mode.h"
#include "net.h"
#include "guide.h"
#include "meas.h"
#include "records.h"
#include "netscan.h"
#include "power.h"
#include "safe_boot.h"
#include "sdcard.h"
#include "mag.h"
#include "history.h"
#include "soundmeter.h"
#include "soundtest.h"
#include "settings.h"
#include "ui.h"
#include "webauth.h"

extern const uint8_t index_html_start[] asm("_binary_index_html_gz_start");
extern const uint8_t index_html_end[] asm("_binary_index_html_gz_end");
extern const uint8_t i18n_js_start[] asm("_binary_i18n_js_gz_start");
extern const uint8_t i18n_js_end[] asm("_binary_i18n_js_gz_end");
extern const uint8_t uplot_js_start[] asm("_binary_uplot_js_gz_start");
extern const uint8_t uplot_js_end[] asm("_binary_uplot_js_gz_end");
extern const uint8_t uplot_css_start[] asm("_binary_uplot_css_gz_start");
extern const uint8_t uplot_css_end[] asm("_binary_uplot_css_gz_end");
extern const uint8_t icon_png_start[] asm("_binary_icon_png_start");
extern const uint8_t icon_png_end[] asm("_binary_icon_png_end");

namespace web {
namespace {
const char *TAG = "web";

httpd_handle_t s_server = nullptr;
std::mutex s_ws_mu;
std::vector<int> s_ws;                      // WebSocket client sockets
std::vector<int> s_ws_local;                // clients that compute the spectrum themselves ("spec0")
std::atomic<bool> s_updating{false};       // a firmware upload runs: nothing else uses the memory and the radio
std::atomic<int> s_pending{0};              // send jobs queued in the server task
// Where the live stream loses time (/api/state "ws"): how many waveform packets went out, how often the loop found the
// server's queue full, how many frames were skipped ahead, how long one send took and the longest gap between two waveform packets.
struct WsStat {
    std::atomic<char> slow_kind{'0'};
    std::atomic<uint32_t> w_pushed{0}, w_pend_skip{0}, w_skipped_frames{0}, w_room_drop{0}, w_cl_skip{0}, skip_w{0}, skip_f{0}, skip_s{0}, skip_j{0}, slow_len{0}, push_fail{0}, closed{0}, pending_max{0};
    std::atomic<int> send_max_ms{0}, send_last_ms{0}, w_gap_max_ms{0};
    std::atomic<int> send_iv_ms{0}, gap_iv_ms{0};   // the same maxima for the last 30 s only: reset by the log line in stream_task
    std::atomic<int64_t> t_last_w{0};
    struct Cl { int fd = -1; std::atomic<int64_t> t_ok{0}; std::atomic<int> max_ms{0}; wsgate::Gate gate; } cl[8];   // per client: last good send, slowest send
} s_ws_stat;
std::atomic<int> s_big_sends{0};            // the page or a script is being sent right now

// Boards without PSRAM (the Cardputer): a live packet goes out only with room to spare. Every
// packet is copied once per open page into the TCP buffers and the Wi-Fi driver needs its own
// buffers on top; under a load test the free memory once fell to 44 bytes. While the page itself
// is being sent (60-80 KB through the same buffers) the live pictures wait.
constexpr size_t LIVE_RESERVE = 28 * 1024;
bool room_for(size_t bytes) {
    if (board::HAS_PSRAM) return true;
    if (s_big_sends > 0) return false;
    size_t copies = std::max<size_t>(1, size_t(web::clients()));
    return heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >= LIVE_RESERVE + bytes * (copies + 1) &&
           heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >= bytes + 8192;
}

// ---------- helpers ----------
// Owns a JSON tree: freed also when memory runs out half-way (std::bad_alloc), or every failed answer would
// take its part of the memory away for good.
struct Json {
    cJSON *p;
    explicit Json(cJSON *j) : p(j) {}
    ~Json() { cJSON_Delete(p); }
    Json(const Json &) = delete;
    Json &operator=(const Json &) = delete;
    operator cJSON *() const { return p; }
};
// Into an array; without memory for the array the item is freed, not lost.
void add(cJSON *array, cJSON *item) {
    if (!cJSON_AddItemToArray(array, item)) cJSON_Delete(item);
}
std::string to_str(const Json &j) {
    struct Text { char *p; ~Text() { cJSON_free(p); } } t{cJSON_PrintUnformatted(j)};
    if (!j.p || !t.p) throw std::bad_alloc();   // better no answer than "null"
    return t.p;
}

esp_err_t send_json(httpd_req_t *r, const std::string &s) {
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, s.data(), s.size());
}

esp_err_t send_ok(httpd_req_t *r) { return send_json(r, "{\"ok\":true}"); }

bool read_body(httpd_req_t *r, std::string &out, size_t max) {
    if (r->content_len > max) return false;
    out.resize(r->content_len);
    size_t got = 0;
    int silent = 0;   // a client that stops sending must not hold the only server task for good (2 x recv_wait_timeout)
    while (got < r->content_len) {
        int n = httpd_req_recv(r, out.data() + got, r->content_len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++silent >= 2) return false;
            continue;
        }
        if (n <= 0) return false;
        got += n;
    }
    return true;
}

esp_err_t bad(httpd_req_t *r, const char *msg) {
    httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, msg);
    return ESP_FAIL;
}

// Rounded numbers keep the JSON short (cJSON prints doubles with 15+ digits).
void num(cJSON *o, const char *k, double v, int dec = 4) {
    if (!std::isfinite(v)) v = 0;
    double p = std::pow(10.0, dec);
    cJSON_AddNumberToObject(o, k, std::round(v * p) / p);
}

void add_metrics(cJSON *o, const analysis::Result &r, bool full);

// The measurement of the device card (meas.h): the page takes its figure only from here. Codes, not texts: the page translates.
void add_meas(cJSON *o) {
    static const char *const SENS[] = {"vib", "rpm", "snd", "mag"};
    static const char *const STEPS[] = {"idle", "count", "run", "done", "cancelled", "failed"};
    meas::State m = meas::state();
    cJSON *mo = cJSON_AddObjectToObject(o, "meas");
    cJSON_AddNumberToObject(mo, "seq", m.seq);
    cJSON_AddStringToObject(mo, "sensor", SENS[m.sensor]);
    cJSON_AddNumberToObject(mo, "step", m.step);
    cJSON_AddStringToObject(mo, "state", STEPS[m.step]);
    if (m.step == meas::COUNT || m.step == meas::RUN) {
        cJSON_AddNumberToObject(mo, "left", m.left);
        num(mo, "pr", m.progress, 2);
    }
    if (m.sensor == meas::SND && (m.step == meas::COUNT || m.step == meas::RUN)) cJSON_AddStringToObject(mo, "note", "mic");   // sound: no need to keep still, only keep the microphone open
    cJSON_AddNumberToObject(mo, "count", m.count_s);
    num(mo, "turn", m.turn_max, 1);   // the largest turn against the resting vector (degrees), and how many times it counted "moved"
    cJSON_AddNumberToObject(mo, "moves", m.moves);
    cJSON_AddNumberToObject(mo, "seconds", m.seconds);
    if (m.hint != meas::H_NONE) cJSON_AddStringToObject(mo, "hint", m.hint == meas::H_MOVED ? "moved" : m.hint == meas::H_NO_SENSOR ? "no_sensor" : m.hint == meas::H_UNSTEADY ? "unsteady" : m.hint == meas::H_SAT ? "sat" : "no_data");
    if (m.step != meas::DONE) return;
    cJSON_AddNumberToObject(mo, "n", m.n);
    const char *unit = m.sensor == meas::VIB ? "mm/s" : m.sensor == meas::SND ? "dB(A)" : m.sensor == meas::RPM ? "rpm" : "G";   // the field: gauss (1 G = 100 uT)
    cJSON_AddStringToObject(mo, "unit", unit);
    num(mo, "value", m.value, m.sensor == meas::VIB ? 3 : m.sensor == meas::MAG ? 3 : 1);
    if (m.sensor == meas::MAG) num(mo, "value_ut", m.value * 100, 1);
    if (m.sensor != meas::VIB) {
        num(mo, "sd", m.sd, m.sensor == meas::MAG ? 4 : 2);
        num(mo, "min", m.vmin, 3);
        num(mo, "max", m.vmax, 3);
    }
    if (m.sensor == meas::VIB) {
        cJSON_AddNumberToObject(mo, "axis_used", m.axis_used);
        cJSON_AddStringToObject(mo, "kind", m.kind == meas::K_MOTOR ? "motor" : "unit");
        if (m.over) cJSON_AddTrueToObject(mo, "over");
        cJSON *vo = cJSON_AddObjectToObject(mo, "vib");
        add_metrics(vo, m.r, false);
        if (m.kind == meas::K_UNIT) cJSON_DeleteItemFromObject(vo, "zone");   // a unit: the shaft is not known, no zone
    } else if (m.sensor == meas::SND) {
        cJSON *so = cJSON_AddObjectToObject(mo, "snd");
        num(so, "cavitation", m.mean[1], 2), num(so, "bearings", m.mean[2], 2), num(so, "impacts", m.mean[3], 2);
        cJSON_AddBoolToObject(so, "background", soundmeter::state().bg);
    } else if (m.sensor == meas::RPM) {
        cJSON *ro = cJSON_AddObjectToObject(mo, "rpm");
        num(ro, "avg", m.value, 1), num(ro, "spread", m.extra1, 1);
        cJSON_AddNumberToObject(ro, "revs", m.extra0);
        cJSON_AddBoolToObject(ro, "echo", m.flag_a);
    } else {
        cJSON *go = cJSON_AddObjectToObject(mo, "mag");
        num(go, "b", m.mean[0], 3), num(go, "x", m.mean[1], 3), num(go, "y", m.mean[2], 3), num(go, "z", m.mean[3], 3);
        num(go, "ac", m.mean[4], 3), num(go, "hz", m.mean[5], 1);
        cJSON_AddBoolToObject(go, "ac_type", m.flag_a);
        cJSON_AddBoolToObject(go, "sat", m.flag_b);
    }
}

const char *rpm_src(machine::RpmSource s) {
    switch (s) {
    case machine::RPM_AUTO: return "auto";
    case machine::RPM_MANUAL: return "man";
    case machine::RPM_NOMINAL: return "nom";
    default: return "none";
    }
}

// full = with the list of labelled lines (WebSocket); /api/state skips it.
void add_metrics(cJSON *o, const analysis::Result &r, bool full) {
    cJSON_AddNumberToObject(o, "seq", r.seq);
    num(o, "v", r.v_rms);
    cJSON_AddStringToObject(o, "zone", analysis::zone_name(r.zone));
    if (r.overload) cJSON_AddTrueToObject(o, "over");
    cJSON *iso = cJSON_AddObjectToObject(o, "iso");
    num(iso, "ab", r.iso_ab, 2);
    num(iso, "bc", r.iso_bc, 2);
    num(iso, "cd", r.iso_cd, 2);
    cJSON_AddStringToObject(iso, "n", r.iso_name);
    cJSON_AddNumberToObject(o, "worst", r.worst);
    if (r.ori.known) {   // directions: role per sensor axis (0 V, 1 H, 2 A, 3 H2), the axis up, the shaft
        cJSON *ori = cJSON_AddObjectToObject(o, "ori");
        cJSON *ro = cJSON_AddArrayToObject(ori, "r");
        for (int a = 0; a < 3; ++a) add(ro, cJSON_CreateNumber(r.ori.role[a]));
        cJSON_AddNumberToObject(ori, "up", r.ori.up);
        cJSON_AddNumberToObject(ori, "sh", r.ori.shaft);
        cJSON_AddBoolToObject(ori, "vert", r.ori.vertical);
        num(ori, "tilt", r.ori.tilt, 0);
    }
    num(o, "rate", r.rate, 3);
    num(o, "df", r.df, 5);
    cJSON_AddNumberToObject(o, "n", r.n);
    cJSON_AddNumberToObject(o, "avg", r.averages);
    num(o, "f_lo", r.f_lo, 1);
    num(o, "f_hi", r.f_hi, 1);
    num(o, "hf_lo", r.hf_lo, 1);
    cJSON_AddStringToObject(o, "ch", r.main_ch == acq::CH_EXT ? "ext" : "int");
    cJSON_AddBoolToObject(o, "dual", r.dual);
    cJSON *ax = cJSON_AddArrayToObject(o, "axes");
    for (int a = 0; a < 3; ++a) {
        const auto &m = r.axis[a];
        cJSON *x = cJSON_CreateObject();
        num(x, "v", m.v_rms_mms);
        num(x, "a", m.a_rms_g, 5);
        num(x, "pk", m.a_peak_g, 5);
        num(x, "cr", m.crest, 2);
        num(x, "ku", m.kurtosis, 2);
        num(x, "hf", m.hf_rms_g, 5);
        num(x, "fp", m.peak_hz, 2);
        num(x, "fv", m.peak_v_mms);
        num(x, "ve", r.v_eff[a]);
        num(x, "vp", r.mo.v_pump[a]);
        add(ax, x);
    }
    const machine::Output &mo = r.mo;
    cJSON *rpm = cJSON_AddObjectToObject(o, "rpm");
    num(rpm, "hz", mo.rpm_hz, 4);
    cJSON_AddStringToObject(rpm, "src", rpm_src(mo.rpm_src));
    num(rpm, "conf", mo.rpm_conf, 2);
    cJSON_AddBoolToObject(rpm, "approx", mo.approx);
    cJSON *mn = cJSON_AddObjectToObject(o, "mains");
    num(mn, "hz", mo.mains_hz, 2);
    cJSON_AddStringToObject(mn, "src", mo.mains_src == 2 ? "set" : mo.mains_src == 1 ? "auto" : "none");
    cJSON *pk = cJSON_AddObjectToObject(o, "peak");
    num(pk, "hz", mo.peak_hz, 2);
    num(pk, "v", mo.peak_v);
    num(o, "o1", mo.o1_v);
    num(o, "o2", mo.o2_v);
    num(o, "bl", mo.blade_v);
    if (mo.gmf_hz > 0) {
        cJSON *g = cJSON_AddObjectToObject(o, "gear");
        num(g, "hz", mo.gmf_hz, 2);
        num(g, "a", mo.gmf_a, 5);
        num(g, "sb", mo.sb_ratio, 3);
        num(g, "h2", mo.gmf2_ratio, 3);
        cJSON_AddBoolToObject(g, "above", mo.gmf_above);
    }
    num(o, "me_scale", mo.me_scale, 4);
    cJSON *bg = cJSON_AddObjectToObject(o, "bg");
    cJSON_AddBoolToObject(bg, "have", r.bg_have);
    cJSON_AddBoolToObject(bg, "sub", r.bg_sub);
    cJSON_AddBoolToObject(bg, "match", r.bg_match);
    num(o, "coh1x", r.coh_1x, 3);
    cJSON_AddNumberToObject(o, "cohN", r.coh_blocks);
    cJSON *co = cJSON_AddArrayToObject(o, "corr");
    for (auto &c : mo.corr) {
        cJSON *x = cJSON_CreateArray();
        add(x, cJSON_CreateString(c.name.c_str()));
        add(x, cJSON_CreateNumber(std::round(c.lo * 100) / 100));
        add(x, cJSON_CreateNumber(std::round(c.hi * 100) / 100));
        add(x, cJSON_CreateNumber(std::round(c.a_g * 1e6) / 1e6));
        add(co, x);
    }
    cJSON_AddStringToObject(o, "note", mo.bearing_note.c_str());
    if (!full) return;
    cJSON *ls = cJSON_AddArrayToObject(o, "lines");
    for (auto &l : mo.lines) {
        cJSON *x = cJSON_CreateArray();
        add(x, cJSON_CreateNumber(std::round(l.hz * 100) / 100));
        add(x, cJSON_CreateNumber(l.kind));
        add(x, cJSON_CreateString(l.label.c_str()));
        add(ls, x);
    }
}

// ---------- WebSocket push ----------
struct Job {
    httpd_ws_type_t type;
    std::vector<uint8_t> data;
};

void send_job(void *arg) {
    Job *j = static_cast<Job *>(arg);
    int fds[16], nfd = 0;   // no allocation: this runs in the server's task
    {
        std::lock_guard<std::mutex> l(s_ws_mu);
        for (int fd : s_ws) if (nfd < 16) fds[nfd++] = fd;
    }
    httpd_ws_frame_t f = {};
    f.type = j->type;
    f.final = true;
    const uint32_t pend = uint32_t(s_pending.load());
    if (pend > s_ws_stat.pending_max) s_ws_stat.pending_max = pend;
    f.payload = j->data.data();
    f.len = j->data.size();
    for (int i = 0; i < nfd; ++i) {
        int fd = fds[i];
        const int64_t t0 = esp_timer_get_time();
        {
            // Writability check: a client whose socket buffer stays full (it does not read) is skipped for this packet and
            // looked at without waiting for the next second; a ready client may be waited for 40 ms (ws_gate.h). Closed only
            // after 10 s without one successful send.
            WsStat::Cl *g = nullptr;
            for (auto &x : s_ws_stat.cl) if (x.fd == fd) { g = &x; break; }
            if (!g) for (auto &x : s_ws_stat.cl) if (x.fd < 0) { x.fd = fd; x.max_ms = 0; x.t_ok = 0; x.gate = wsgate::Gate(); g = &x; break; }
            fd_set wf;
            FD_ZERO(&wf);
            FD_SET(fd, &wf);
            const int wait = g ? g->gate.wait_us(t0) : 0;
            struct timeval z = {0, wait};
            const bool text_or_bin = j->type == HTTPD_WS_TYPE_BINARY || j->type == HTTPD_WS_TYPE_TEXT;
            const bool ready = !text_or_bin || select(fd + 1, nullptr, &wf, nullptr, &z) > 0;
            if (g) g->gate.result(ready, esp_timer_get_time());
            if (!ready) {
                ++s_ws_stat.w_cl_skip;
                {   // by kind: W waveform, F fine sound spectrum, S spectrum, j text
                    const char k = j->type == HTTPD_WS_TYPE_BINARY && !j->data.empty() ? char(j->data[0]) : 'j';
                    ++(k == 'W' ? s_ws_stat.skip_w : k == 'F' ? s_ws_stat.skip_f : k == 'S' ? s_ws_stat.skip_s : s_ws_stat.skip_j);
                }
                bool dead = false;
                for (auto &x : s_ws_stat.cl)
                    if (x.fd == fd && x.t_ok && t0 - x.t_ok > 10000000) dead = true;
                if (!dead) continue;
                ++s_ws_stat.closed;
                httpd_sess_trigger_close(s_server, fd);
                for (auto &x : s_ws_stat.cl) if (x.fd == fd) x.fd = -1;
                std::lock_guard<std::mutex> l(s_ws_mu);
                s_ws.erase(std::remove(s_ws.begin(), s_ws.end(), fd), s_ws.end());
                s_ws_local.erase(std::remove(s_ws_local.begin(), s_ws_local.end(), fd), s_ws_local.end());
                continue;
            }
        }
        // A client that does not read must not hold the only server task for the 10 s of
        // send_wait_timeout: wait 0.4 s at most per send call, a frame is two calls (header, payload): 1.3-1.6 s were seen in the 0.5.4 run with 0.7 s, then drop it (the page reconnects).
        struct timeval tv = {0, 400000};
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        bool ok = httpd_ws_get_fd_info(s_server, fd) == HTTPD_WS_CLIENT_WEBSOCKET &&
                  httpd_ws_send_frame_async(s_server, fd, &f) == ESP_OK;
        // The server purges the least recently used connection when a new one finds the table full (lru_purge_enable). It counts
        // only what a socket RECEIVES, and a page sends nothing after its first words: without this the live sockets looked the
        // oldest of all and were closed by every new page load or poll, and the page reconnected (closed 5 -> 15 in 20 minutes).
        if (ok) httpd_sess_update_lru_counter(s_server, fd);
        const int ms = int((esp_timer_get_time() - t0) / 1000);
        s_ws_stat.send_last_ms = ms;
        if (ms > s_ws_stat.send_iv_ms) s_ws_stat.send_iv_ms = ms;
        if (ms > s_ws_stat.send_max_ms) {
            s_ws_stat.send_max_ms = ms;
            s_ws_stat.slow_len = uint32_t(f.len);          // which packet was the slowest: kind and size
            s_ws_stat.slow_kind = f.len ? (j->type == HTTPD_WS_TYPE_BINARY ? char(j->data[0]) : 'j') : '0';
        }
        {
            WsStat::Cl *c = nullptr;
            for (auto &x : s_ws_stat.cl) if (x.fd == fd) { c = &x; break; }
            if (!c) for (auto &x : s_ws_stat.cl) if (x.fd < 0) { x.fd = fd; x.max_ms = 0; c = &x; break; }
            if (c) {
                if (ok) c->t_ok = esp_timer_get_time();
                if (ms > c->max_ms) c->max_ms = ms;
            }
        }
        if (!ok) {
            ++s_ws_stat.closed;
            httpd_sess_trigger_close(s_server, fd);   // a half-sent frame leaves the stream unusable
            for (auto &x : s_ws_stat.cl) if (x.fd == fd) x.fd = -1;
            std::lock_guard<std::mutex> l(s_ws_mu);
            s_ws.erase(std::remove(s_ws.begin(), s_ws.end(), fd), s_ws.end());
            s_ws_local.erase(std::remove(s_ws_local.begin(), s_ws_local.end(), fd), s_ws_local.end());
            ESP_LOGI(TAG, "WebSocket %d closed", fd);
        }
    }
    delete j;
    --s_pending;
}

void push(httpd_ws_type_t type, std::vector<uint8_t> &&data) {
    Job *j = new Job{type, std::move(data)};
    ++s_pending;
    if (httpd_queue_work(s_server, send_job, j) != ESP_OK) {
        ++s_ws_stat.push_fail;
        delete j;
        --s_pending;
    }
}

template <typename T>
void put(std::vector<uint8_t> &b, size_t at, T v) { memcpy(b.data() + at, &v, sizeof(T)); }

// The device sends its spectrum only while a page asks for it: a dual-sensor setup (clean, coherence)
// or a page that did not say "spec0". The others compute it from the signal.
bool wants_spectrum() {
    std::lock_guard<std::mutex> l(s_ws_mu);
    for (int fd : s_ws)
        if (std::find(s_ws_local.begin(), s_ws_local.end(), fd) == s_ws_local.end()) return true;
    return false;
}

// Pushes the waveform every 100 ms and every new analysis result.
void stream_task(void *) {
    uint64_t wave_next = 0;
    uint32_t session = 0, seq = 0;
    int ch = -1, log_tick = 0;
    const int MAX_WAVE = board::CARDPUTER ? 240 : 480;   // frames per packet (150 / 300 ms at 1600 Hz)
    while (true) try {
        vTaskDelay(pdMS_TO_TICKS(100));
        if (clients() > 0 && ++log_tick >= 300) {   // every 30 s while a page is open: where does a pause come from (serial log of a long run)
            log_tick = 0;
            ESP_LOGI(TAG, "ws: clients %d, W gap %d ms, send %d ms (max %d), pending %u/%u, skipped W %u F %u S %u j %u, w_pend_skip %u, push_fail %u, closed %u, heap %u/%u",
                     clients(), s_ws_stat.gap_iv_ms.exchange(0), s_ws_stat.send_iv_ms.exchange(0), s_ws_stat.send_max_ms.load(),
                     unsigned(s_pending.load()), s_ws_stat.pending_max.load(), s_ws_stat.skip_w.load(), s_ws_stat.skip_f.load(), s_ws_stat.skip_s.load(),
                     s_ws_stat.skip_j.load(), s_ws_stat.w_pend_skip.load(), s_ws_stat.push_fail.load(), s_ws_stat.closed.load(),
                     unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)), unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
        }
        int mch = acq::main_ch();
        if (clients() == 0 || s_updating) { wave_next = acq::head(mch); continue; }
        // The other functions: their fast figures ten times a second, the page draws them live.
        if (int fn = ui::func(); fn != 0 && fn != 7) {   // 7 = the pump measurement: it needs the vibration like function 0
            wave_next = acq::head(mch);
            if (s_pending >= 2 || (fn > 3 && fn != 6)) continue;
            char js[560];   // the sound line carries the 58 bands too
            int len = 0;
            if (fn == 1 && tacho::AVAILABLE && tacho::enabled()) {
                tacho::State t = tacho::state();
                len = snprintf(js, sizeof js, "{\"t\":\"l\",\"f\":1,\"rpm\":%.1f,\"echo\":%d,\"revs\":%d,\"ok\":%d}", t.rpm, t.echo_now ? 1 : 0, t.revs, t.steady ? 1 : 0);
            } else if (fn == 2) {
                soundmeter::State m = soundmeter::state();
                if (m.running) {
                    len = snprintf(js, sizeof js, "{\"t\":\"l\",\"f\":2,\"dba\":%.1f,\"cav\":%.2f,\"bear\":%.2f,\"imp\":%.2f", m.dba, m.cav, m.bear, m.imp);
                    if (len > 0 && len < 120) {   // the spectrum for the page, with every figure: 10 a second, dB x 2
                        len += snprintf(js + len, sizeof js - len, ",\"bd\":[");
                        for (int i = 0; i < soundmeter::NBANDS && len < int(sizeof js) - 12; ++i)
                            len += snprintf(js + len, sizeof js - len, "%s%d", i ? "," : "", int(std::lround(std::clamp(m.band[i], 0.f, 127.f) * 2)));
                        if (len < int(sizeof js) - 4) len += snprintf(js + len, sizeof js - len, "]");
                    }
                    if (len < int(sizeof js) - 2) len += snprintf(js + len, sizeof js - len, "}");
                }
            } else if (fn == 6 && mag::AVAILABLE && mag::enabled()) {
                mag::State m = mag::state();
                if (m.found && m.r.valid)
                    len = snprintf(js, sizeof js, "{\"t\":\"l\",\"f\":7,\"b\":%.3f,\"x\":%.3f,\"y\":%.3f,\"z\":%.3f,\"ac\":%.3f,\"hz\":%.1f,\"ty\":%d,\"sat\":%d}",
                                   m.r.field, m.r.x, m.r.y, m.r.z, m.r.ac, m.r.hz, m.r.ac_type ? 1 : 0, m.saturated ? 1 : 0);
            } else if (fn == 3) {
                bridge::State b = bridge::state();
                if (b.ready)
                    len = snprintf(js, sizeof js, "{\"t\":\"l\",\"f\":3,\"r\":%.2f,\"p\":%.2f}", b.roll_now, b.pitch_now);
            }
            if (len > 0 && len < int(sizeof js) && room_for(size_t(len))) push(HTTPD_WS_TYPE_TEXT, std::vector<uint8_t>(js, js + len));
            if (fn == 2) {   // the fine spectrum, every frame (~30 a second) in batches: 'F', 2, u16 frames, u16 lines, u16 h (line k at k*8000/h Hz), then per frame [u16 age ms][lines bytes]
                static uint32_t fseq = 0;
                soundmeter::fine_want();
                int nf = soundmeter::fine_pending(fseq), lines = soundmeter::fine_lines();
                if (nf > 0 && s_pending < 3 && room_for(size_t(8 + nf * (2 + lines)))) {
                    std::vector<uint8_t> b(size_t(8 + nf * (2 + lines)));
                    int h = 0, n = soundmeter::fine(b.data() + 8, fseq, h, nf);
                    if (n > 0 && n <= nf) {
                        b.resize(size_t(8 + n * (2 + lines)));
                        b[0] = 'F', b[1] = 2;
                        put<uint16_t>(b, 2, uint16_t(n));
                        put<uint16_t>(b, 4, uint16_t(lines));
                        put<uint16_t>(b, 6, uint16_t(h));
                        push(HTTPD_WS_TYPE_BINARY, std::move(b));
                    }
                }
            }
            continue;
        }
        // The Cardputer (no PSRAM) keeps fewer packets in flight: each spectrum is ~6 KB.
        const int max_pending = board::CARDPUTER ? 2 : 4;
        // Waveform: 'W', 0, u16 count, f32 rate, u32 first index, then count*3 f32 (g)
        if (s_pending >= max_pending - 1) ++s_ws_stat.w_pend_skip;
        if (s_pending < max_pending - 1) {
            uint64_t head = acq::head(mch);
            if (acq::session(mch) != session || mch != ch) { session = acq::session(mch); ch = mch; wave_next = head; }
            if (head > wave_next + MAX_WAVE) {   // slow link: skip ahead
                s_ws_stat.w_skipped_frames += uint32_t(head - MAX_WAVE - wave_next);
                wave_next = head - MAX_WAVE;
            }
            int n = int(head - wave_next);
            if (n > 0 && !room_for(12 + size_t(n) * 12)) {
                wave_next = head;   // little memory left: drop this piece of the signal
                ++s_ws_stat.w_room_drop;
                n = 0;
            }
            if (n > 0) {
                std::vector<uint8_t> b(12 + size_t(n) * 12);
                b[0] = 'W';
                b[1] = 0;
                put<uint16_t>(b, 2, uint16_t(n));
                put<float>(b, 4, acq::rate(mch));
                put<uint32_t>(b, 8, uint32_t(wave_next));
                if (acq::copy(mch, wave_next, n, reinterpret_cast<float *>(b.data() + 12), session)) {
                    const int64_t tn = esp_timer_get_time(), tl = s_ws_stat.t_last_w.exchange(tn);
                    if (tl) { int gap = int((tn - tl) / 1000); if (gap > s_ws_stat.w_gap_max_ms) s_ws_stat.w_gap_max_ms = gap; if (gap > s_ws_stat.gap_iv_ms) s_ws_stat.gap_iv_ms = gap; }
                    ++s_ws_stat.w_pushed;
                    push(HTTPD_WS_TYPE_BINARY, std::move(b));
                }
                wave_next = head;
            }
        }
        // New result: metrics (JSON text) + spectra
        //   'S', count, u16 bins, f32 df, f32 rate, u32 seq, count*bins f32
        //   arrays: 3 x line RMS (g); with two sensors also 3 x cleaned, 3 x gamma^2.
        if (analysis::seq() != seq && s_pending < max_pending) {
            {
                seq = analysis::seq();
                if (!room_for(3072)) continue;
                analysis::Result r = analysis::latest(false);   // metrics only: the spectrum goes below without a copy
                if (!r.seq) continue;
                Json o(cJSON_CreateObject());
                cJSON_AddStringToObject(o, "t", "m");
                add_metrics(o, r, true);
                cJSON_AddBoolToObject(o, "frozen", analysis::frozen());
                std::string js = to_str(o);
                push(HTTPD_WS_TYPE_TEXT, std::vector<uint8_t>(js.begin(), js.end()));
            }
            if (!wants_spectrum()) continue;   // every page computes it from the signal
            if (!room_for(16 + size_t(analysis::latest(false).n / 2 + 1) * 3 * 4)) continue;
            std::vector<uint8_t> b = analysis::spectrum_packet();
            if (b.empty()) continue;
            push(HTTPD_WS_TYPE_BINARY, std::move(b));
        }
    } catch (const std::bad_alloc &) {
        ESP_LOGW(TAG, "Not enough memory for a live packet: skipped");
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

// ---------- handlers ----------
esp_err_t send_gz(httpd_req_t *r, const char *type, const uint8_t *a, const uint8_t *b, const char *cache = "max-age=86400") {
    httpd_resp_set_type(r, type);
    httpd_resp_set_hdr(r, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(r, "Cache-Control", cache);
    struct Busy { Busy() { ++s_big_sends; } ~Busy() { --s_big_sends; } } busy;   // the live pictures wait meanwhile
    return httpd_resp_send(r, reinterpret_cast<const char *>(a), b - a);
}
// The page and its texts are compressed at build time (main/CMakeLists.txt): 4 times less to send.
esp_err_t h_index(httpd_req_t *r) {
    return send_gz(r, "text/html; charset=utf-8", index_html_start, index_html_end, "no-cache");
}

esp_err_t h_i18n_js(httpd_req_t *r) {
    return send_gz(r, "application/javascript; charset=utf-8", i18n_js_start, i18n_js_end, "no-cache");
}
esp_err_t h_uplot_js(httpd_req_t *r) { return send_gz(r, "application/javascript", uplot_js_start, uplot_js_end); }
esp_err_t h_uplot_css(httpd_req_t *r) { return send_gz(r, "text/css", uplot_css_start, uplot_css_end); }
// Home-screen shortcut: icon and web app manifest (the name on the phone's screen: Камертон).
esp_err_t h_icon(httpd_req_t *r) {
    httpd_resp_set_type(r, "image/png");
    httpd_resp_set_hdr(r, "Cache-Control", "max-age=86400");
    return httpd_resp_send(r, reinterpret_cast<const char *>(icon_png_start), icon_png_end - icon_png_start);
}
esp_err_t h_manifest(httpd_req_t *r) {
    static const char js[] = "{\"name\":\"Камертон\",\"short_name\":\"Камертон\",\"start_url\":\"/\",\"display\":\"standalone\","
                             "\"background_color\":\"#0d0f14\",\"theme_color\":\"#0d0f14\","
                             "\"icons\":[{\"src\":\"/icon.png\",\"sizes\":\"180x180\",\"type\":\"image/png\"}]}";
    httpd_resp_set_type(r, "application/manifest+json");
    return httpd_resp_send(r, js, sizeof js - 1);
}

// Live pages at once: the Cardputer feeds two, a third waits (the page reconnects on its own
// and gets in when another one closes); the stick feeds eight.
constexpr size_t MAX_LIVE = board::HAS_PSRAM ? 8 : 2;
bool ws_add(int fd) {
    std::lock_guard<std::mutex> l(s_ws_mu);
    if (std::find(s_ws.begin(), s_ws.end(), fd) != s_ws.end()) return true;
    if (s_ws.size() >= MAX_LIVE) {
        ESP_LOGW(TAG, "WebSocket %d refused: %u live pages already", fd, unsigned(s_ws.size()));
        return false;
    }
    s_ws.push_back(fd);
    for (auto &x : s_ws_stat.cl) if (x.fd == fd) x.fd = -1;   // a slot left by an earlier client with this fd must not judge the new one
    ESP_LOGI(TAG, "WebSocket %d open (%u clients)", fd, unsigned(s_ws.size()));
    return true;
}

// A page that does not fit gets one line before the server closes it, so that it can say "too many pages"
// (and retry slowly) instead of flashing "online" / "offline" every two seconds.
void ws_busy(httpd_req_t *r) {
    char js[40];
    int n = snprintf(js, sizeof js, "{\"t\":\"busy\",\"max\":%u}", unsigned(MAX_LIVE));
    httpd_ws_frame_t f = {};
    f.type = HTTPD_WS_TYPE_TEXT;
    f.payload = reinterpret_cast<uint8_t *>(js);
    f.len = size_t(n);
    httpd_ws_send_frame_async(r->handle, httpd_req_to_sockfd(r), &f);
}

// ESP-IDF 5.5 does not call the handler on the handshake (0.1 counted on that
// and never streamed on the real stick): the client is registered by the
// post-handshake callback and, as a fallback, by its first message ("hi").
esp_err_t ws_post_handshake(httpd_req_t *r) {
    ws_add(httpd_req_to_sockfd(r));
    return ESP_OK;
}

esp_err_t h_ws(httpd_req_t *r) {
    if (r->method == HTTP_GET) {
        if (ws_add(httpd_req_to_sockfd(r))) return ESP_OK;
        ws_busy(r);
        return ESP_FAIL;   // FAIL closes it
    }
    httpd_ws_frame_t f = {};
    if (httpd_ws_recv_frame(r, &f, 0) != ESP_OK) return ESP_FAIL;
    if (f.len >= 256) return ESP_FAIL;   // the page sends only short words: close instead of losing the frame border
    if (f.len) {
        uint8_t buf[256];
        f.payload = buf;
        if (httpd_ws_recv_frame(r, &f, f.len) != ESP_OK) return ESP_FAIL;
        int fd = httpd_req_to_sockfd(r);
        bool local = f.len == 5 && !memcmp(buf, "spec0", 5), dev = f.len == 5 && !memcmp(buf, "spec1", 5);
        if (f.len == 5 && !memcmp(buf, "fps", 3) && buf[3] >= '0' && buf[3] <= '9' && buf[4] >= '0' && buf[4] <= '9') soundmeter::fine_rate((buf[3] - '0') * 10 + (buf[4] - '0'));   // "fps10".."fps30" (the page sends 10 or 30): the page's wish for the sound map
        if (local || dev) {
            std::lock_guard<std::mutex> l(s_ws_mu);
            s_ws_local.erase(std::remove(s_ws_local.begin(), s_ws_local.end(), fd), s_ws_local.end());
            if (local) s_ws_local.push_back(fd);
        }
    }
    if (f.type != HTTPD_WS_TYPE_CLOSE && !ws_add(httpd_req_to_sockfd(r))) {
        ws_busy(r);
        return ESP_FAIL;
    }
    return ESP_OK;
}

// Version of the last image the bootloader rejected and went back from; "" if none.
static std::string refused_version() {
    const esp_partition_t *p = esp_ota_get_last_invalid_partition();
    esp_app_desc_t d;
    if (!p || p == esp_ota_get_running_partition() || esp_ota_get_partition_description(p, &d) != ESP_OK) return std::string();
    return std::string(d.version, strnlen(d.version, sizeof d.version));
}

static std::atomic<int64_t> s_last_state{0};
static std::mutex s_addr_mu;
static std::string s_page_addr;   // the address this stick has on the network the page is open from (192.168.4.1 in its own one)
// The local address of the connection a request came over: the one the page was opened at.
static std::string local_ip(httpd_req_t *r) {
    sockaddr_storage sa = {};
    socklen_t sl = sizeof sa;
    if (getsockname(httpd_req_to_sockfd(r), reinterpret_cast<sockaddr *>(&sa), &sl) != 0) return std::string();
    const uint8_t *ip = nullptr;
    if (sa.ss_family == AF_INET) ip = reinterpret_cast<uint8_t *>(&reinterpret_cast<sockaddr_in *>(&sa)->sin_addr);
#if CONFIG_LWIP_IPV6
    else if (sa.ss_family == AF_INET6) {
        const uint8_t *a = reinterpret_cast<uint8_t *>(&reinterpret_cast<sockaddr_in6 *>(&sa)->sin6_addr);
        if (a[10] == 0xFF && a[11] == 0xFF) ip = a + 12;
    }
#endif
    if (!ip || !ip[0]) return std::string();
    char b[20];
    snprintf(b, sizeof b, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    return b;
}
esp_err_t h_state(httpd_req_t *r) {
    s_last_state = esp_timer_get_time();
    if (std::string a = local_ip(r); !a.empty()) { std::lock_guard<std::mutex> l(s_addr_mu); s_page_addr = a; }
    analysis::Result res = analysis::latest(false);
    Json o(cJSON_CreateObject());
    cJSON_AddStringToObject(o, "version", VIBRO_VERSION);
    // An update that did not live long enough to be confirmed: the bootloader went back to this one.
    // Reported even when it is the same version as the one running: a manual reinstall of the same version
    // that the bootloader rejected must not look like a success. A later successful update rewrites that
    // slot and clears the mark, and the running slot is never counted, so nothing stale is shown.
    const std::string refused = refused_version();
    if (!refused.empty()) cJSON_AddStringToObject(o, "upd_failed", refused.c_str());
    // factory MAC (survives reflashing) and the stick's own key for the analysis server and the bot
    cJSON_AddStringToObject(o, "device_id", settings::device_id().c_str());
    bool trusted = webauth::trusted(r);
    cJSON_AddBoolToObject(o, "auth", trusted);
    if (trusted) cJSON_AddStringToObject(o, "device_key", settings::device_key().c_str());
    cJSON_AddStringToObject(o, "model", BOARD_MODEL);
    if (sdcard::state() != sdcard::NOT_BUILT) {
        cJSON *sd = cJSON_AddObjectToObject(o, "sd");
        cJSON_AddStringToObject(sd, "state", sdcard::state() == sdcard::OK ? "ok" : sdcard::state() == sdcard::BAD ? "bad" : "none");
        cJSON_AddNumberToObject(sd, "free_mb", sdcard::free_mb());
        cJSON_AddBoolToObject(sd, "recording", sdcard::recording());
        cJSON_AddNumberToObject(sd, "rec_s", sdcard::rec_seconds());
    }
    cJSON_AddNumberToObject(o, "uptime", double(esp_timer_get_time() / 1000000));
    cJSON_AddNumberToObject(o, "rboot", records::boot_id());   // which start of the stick this is (records: "boot")
    cJSON_AddNumberToObject(o, "chip_c", idle::chip_c());
    cJSON_AddBoolToObject(o, "standby", idle::active());
    cJSON_AddNumberToObject(o, "heap", heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(o, "heap_min", heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(o, "heap_big", heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    cJSON_AddNumberToObject(o, "live", clients());
    cJSON_AddNumberToObject(o, "psram", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    cJSON_AddStringToObject(o, "reset", safe_boot::last_reset().c_str());
    cJSON_AddStringToObject(o, "crash", safe_boot::crash_info().c_str());
    cJSON_AddBoolToObject(o, "safe_mode", safe_boot::safe_mode());
    cJSON_AddStringToObject(o, "ip", net::ip().c_str());
    cJSON_AddStringToObject(o, "ssid", net::ssid().c_str());
    cJSON_AddNumberToObject(o, "rssi", net::rssi());
    cJSON_AddBoolToObject(o, "ap", net::ap_active());
    power::State ps = power::state();
    cJSON_AddNumberToObject(o, "battery", ps.pct);
    cJSON_AddBoolToObject(o, "charging", ps.charging);
    cJSON_AddNumberToObject(o, "battery_mv", ps.mv);
    cJSON_AddBoolToObject(o, "usb", ps.usb);
    cJSON_AddBoolToObject(o, "battery_low", ps.low || ps.shutting_down);
    cJSON_AddNumberToObject(o, "clients", clients());
    {   // the live stream: where it loses time (see WsStat)
        cJSON *w = cJSON_AddObjectToObject(o, "ws");
        cJSON_AddNumberToObject(w, "w_pushed", s_ws_stat.w_pushed);
        cJSON_AddNumberToObject(w, "w_pend_skip", s_ws_stat.w_pend_skip);    // loop turns that found the server queue full
        cJSON_AddNumberToObject(w, "w_skipped_frames", s_ws_stat.w_skipped_frames);   // samples left out when the link was slow
        cJSON_AddNumberToObject(w, "w_room_drop", s_ws_stat.w_room_drop);
        { char k[2] = {s_ws_stat.slow_kind.load(), 0}; cJSON_AddStringToObject(w, "slow_kind", k); }
        cJSON_AddNumberToObject(w, "slow_len", s_ws_stat.slow_len);
        cJSON_AddNumberToObject(w, "skip_w", s_ws_stat.skip_w);
        cJSON_AddNumberToObject(w, "skip_f", s_ws_stat.skip_f);
        cJSON_AddNumberToObject(w, "skip_s", s_ws_stat.skip_s);
        cJSON_AddNumberToObject(w, "skip_j", s_ws_stat.skip_j);
        cJSON_AddNumberToObject(w, "w_cl_skip", s_ws_stat.w_cl_skip);   // packets not sent to a client whose socket was full
        cJSON_AddNumberToObject(w, "push_fail", s_ws_stat.push_fail);
        cJSON_AddNumberToObject(w, "closed", s_ws_stat.closed);
        cJSON_AddNumberToObject(w, "pending", s_pending.load());
        cJSON_AddNumberToObject(w, "pending_max", s_ws_stat.pending_max);
        cJSON_AddNumberToObject(w, "send_last_ms", s_ws_stat.send_last_ms);
        cJSON_AddNumberToObject(w, "send_max_ms", s_ws_stat.send_max_ms);
        cJSON_AddNumberToObject(w, "w_gap_max_ms", s_ws_stat.w_gap_max_ms);
        cJSON_AddNumberToObject(w, "since_last_w_ms", s_ws_stat.t_last_w ? int((esp_timer_get_time() - s_ws_stat.t_last_w) / 1000) : -1);
        cJSON *cl = cJSON_AddArrayToObject(w, "clients");
        for (auto &x : s_ws_stat.cl) {
            if (x.fd < 0) continue;
            cJSON *c = cJSON_CreateObject();
            cJSON_AddNumberToObject(c, "fd", x.fd);
            cJSON_AddNumberToObject(c, "last_ok_ago_ms", x.t_ok ? int((esp_timer_get_time() - x.t_ok) / 1000) : -1);
            cJSON_AddNumberToObject(c, "send_max_ms", x.max_ms);
            cJSON_AddItemToArray(cl, c);
        }
    }
    auto sensor_json = [](cJSON *s, const acq::Status &st) {
        cJSON_AddBoolToObject(s, "running", st.running);
        cJSON_AddStringToObject(s, "error", st.error.c_str());
        cJSON_AddStringToObject(s, "name", st.info.name);
        num(s, "rate", st.rate, 3);
        cJSON_AddNumberToObject(s, "nominal", st.info.rate_hz);
        cJSON_AddBoolToObject(s, "rate_exact", st.rate_exact);
        cJSON_AddNumberToObject(s, "bandwidth", st.info.bandwidth_hz);
        cJSON_AddNumberToObject(s, "range_g", st.info.range_g);
        num(s, "lsb_mg", st.info.lsb_mg, 4);
        cJSON_AddNumberToObject(s, "frames", double(st.frames));
        cJSON_AddNumberToObject(s, "overflows", st.overflows);
    };
    int mch = acq::main_ch();
    // "sensor" = the one measuring (as in 0.1); "sensors" = both channels.
    sensor_json(cJSON_AddObjectToObject(o, "sensor"), acq::status(mch));
    cJSON *ss = cJSON_AddObjectToObject(o, "sensors");
    sensor_json(cJSON_AddObjectToObject(ss, "int"), acq::status(acq::CH_INT));
    sensor_json(cJSON_AddObjectToObject(ss, "ext"), acq::status(acq::CH_EXT));
    cJSON_AddNumberToObject(o, "mode", settings::get().sensor);
    cJSON_AddStringToObject(o, "main", mch == acq::CH_EXT ? "ext" : "int");
    cJSON_AddBoolToObject(o, "dual", acq::dual());
    cJSON_AddStringToObject(o, "notice", acq::notice().c_str());
    if (board::HAS_VIBRO) {
    analysis::BgInfo bi = analysis::bg_info();
    cJSON *bg = cJSON_AddObjectToObject(o, "bg");
    cJSON_AddBoolToObject(bg, "have", bi.have);
    cJSON_AddBoolToObject(bg, "recording", bi.recording);
    num(bg, "progress", bi.progress, 2);
    cJSON_AddBoolToObject(bg, "sub", bi.sub);
    cJSON_AddBoolToObject(bg, "match", bi.match);
    num(bg, "seconds", bi.seconds, 1);
    cJSON_AddNumberToObject(bg, "bins", bi.bins);
    num(bg, "df", bi.df, 5);
    }
    cJSON_AddBoolToObject(o, "frozen", analysis::frozen());
    cJSON_AddNumberToObject(o, "page", ui::page());
    if (board::HAS_VIBRO) {    // the step-by-step measurement
        guide::State g = guide::state();
        cJSON *go = cJSON_AddObjectToObject(o, "guide");
        cJSON_AddNumberToObject(go, "step", g.step);
        cJSON_AddNumberToObject(go, "kind", g.kind);
        cJSON_AddBoolToObject(go, "vert", g.vertical);
        cJSON_AddNumberToObject(go, "pt", g.point);
        cJSON_AddNumberToObject(go, "left", g.left);
        cJSON_AddNumberToObject(go, "cnt", g.count_s);
        num(go, "pr", g.progress, 2);
        cJSON_AddNumberToObject(go, "hint", g.hint);
        cJSON_AddNumberToObject(go, "walk", g.walk);
        cJSON_AddNumberToObject(go, "n", guide::points(g));
        cJSON_AddBoolToObject(go, "mag_skip", guide::mag_skipped());
        if (g.kind == guide::UNIT) cJSON_AddNumberToObject(go, "units", g.units);   // points chosen for a full walk on a unit
        if (g.express) cJSON_AddTrueToObject(go, "express");
        if (g.want_express) cJSON_AddTrueToObject(go, "want_ex");   // the mode chosen on the page for the next walk
        num(go, "ab", g.ab, 2), num(go, "bc", g.bc, 2), num(go, "cd", g.cd, 2);
        cJSON *pa = cJSON_AddArrayToObject(go, "pts");
        for (int i = 0; i < guide::points(g); ++i) {
            cJSON *p = cJSON_CreateObject();
            if (!g.pts[i].done) { add(pa, p); continue; }
            num(p, "v", g.pts[i].v, 3);
            cJSON_AddNumberToObject(p, "z", g.pts[i].zone);
            if (g.pts[i].over) cJSON_AddTrueToObject(p, "o");
            if (g.pts[i].mag) {   // the magnetometer at this point: a reference, no verdict
                num(p, "mb", g.pts[i].mag_b, 3), num(p, "mac", g.pts[i].mag_ac, 3), num(p, "mhz", g.pts[i].mag_hz, 1);
            }
            if (g.pts[i].dir[2] >= 0) {
                num(p, "a", g.pts[i].dir[0], 3), num(p, "b", g.pts[i].dir[1], 3), num(p, "c", g.pts[i].dir[2], 3);
            }
            add(pa, p);   // frees it if there is no memory
        }
    }
    add_meas(o);
    cJSON_AddNumberToObject(o, "func", ui::func());
    if (ui::boot_link()) cJSON_AddTrueToObject(o, "boot");
    cJSON_AddBoolToObject(o, "vibro", board::HAS_VIBRO);
    cJSON_AddBoolToObject(o, "tacho_hw", tacho::AVAILABLE);
    cJSON_AddBoolToObject(o, "net_hw", netscan::AVAILABLE);
    cJSON_AddBoolToObject(o, "mag_hw", mag::AVAILABLE);
    if (mag::AVAILABLE) {
        mag::State m = mag::state();
        if (m.enabled) {   // the Magnetometer function is open
            cJSON *mo = cJSON_AddObjectToObject(o, "mag");
            cJSON_AddBoolToObject(mo, "found", m.found);
            cJSON_AddStringToObject(mo, "chip", m.chip);
            if (m.found) {
                cJSON_AddBoolToObject(mo, "zeroing", m.r.zeroing || !m.r.valid);
                num(mo, "b", m.r.field, 3);
                num(mo, "x", m.r.x, 3);
                num(mo, "y", m.r.y, 3);
                num(mo, "z", m.r.z, 3);
                num(mo, "ac", m.r.ac, 3);
                num(mo, "hz", m.r.hz, 1);
                cJSON_AddBoolToObject(mo, "ac_type", m.r.ac_type);
                cJSON_AddBoolToObject(mo, "sat", m.saturated);
                num(mo, "range", m.range_gs, 1);
            }
            num(mo, "ref", m.ref, 3);
            cJSON_AddBoolToObject(mo, "rec", m.recording);
            cJSON_AddNumberToObject(mo, "rec_n", m.rec_n);
            cJSON_AddBoolToObject(mo, "rec_have", m.rec_have);
            cJSON_AddNumberToObject(mo, "rec_max", cfg::MAG_REC_MAX);
            cJSON_AddNumberToObject(mo, "rec_ms", m.rec_ms);
#ifdef KMTN_MAG_BOOT_TEST
            cJSON_AddNumberToObject(mo, "stack_free", mag::test_stack_free());
#endif
        }
    }
    if (tacho::AVAILABLE && tacho::enabled()) {   // tachometer screen open
        tacho::State t = tacho::state();
        cJSON *to = cJSON_AddObjectToObject(o, "tacho");
        num(to, "rpm", t.rpm, 1);
        num(to, "avg", t.avg, 1);
        num(to, "spread", t.spread, 1);
        cJSON_AddNumberToObject(to, "revs", t.revs);
        cJSON_AddNumberToObject(to, "echoes", t.echoes);
        cJSON_AddBoolToObject(to, "echo", t.echo_now);
        cJSON_AddBoolToObject(to, "ok", t.steady);   // the last revolutions agree: a mark is turning
        tacho::Test tt = tacho::test();
        if (tt.phase != tacho::T_WAIT) {
            cJSON *te = cJSON_AddObjectToObject(to, "test");
            cJSON_AddStringToObject(te, "phase", tt.phase == tacho::T_DONE ? "done" : "running");
            cJSON_AddNumberToObject(te, "revs", tt.revs);
            num(te, "angle", tt.angle, 1);
            num(te, "rpm", tt.rpm, 1);
            num(te, "spread", tt.spread, 1);
            cJSON_AddBoolToObject(te, "passed", tt.passed);
        }
    }
    {
        bridge::State b = bridge::state();
        cJSON *bo = cJSON_AddObjectToObject(o, "bridge");
        cJSON_AddBoolToObject(bo, "ready", b.ready);
        cJSON_AddBoolToObject(bo, "mode", bridge::mode());
        if (b.ready) {
        num(bo, "heel", b.heel, 2);
        num(bo, "trim", b.trim, 2);
        num(bo, "roll_now", b.roll_now, 2);
        num(bo, "pitch_now", b.pitch_now, 2);
        if (b.zeroing > 0) num(bo, "zeroing", b.zeroing, 0);
        num(bo, "roll_t", b.roll_t, 1);
        num(bo, "roll_amp", b.roll_amp, 2);
        num(bo, "pitch_t", b.pitch_t, 1);
        num(bo, "pitch_amp", b.pitch_amp, 2);
        num(bo, "heave_t", b.heave_t, 1);
        num(bo, "az_rms", b.az_rms, 3);
        num(bo, "az_max", b.az_max, 3);
        cJSON_AddNumberToObject(bo, "slams_h", b.slams_h);
        num(bo, "gm", b.gm, 2);
        num(bo, "a_bow", b.a_bow, 3);
        cJSON_AddNumberToObject(bo, "resonance", b.resonance);
        num(bo, "seconds", b.seconds, 0);
        }
    }
    {
        soundmeter::State sm = soundmeter::state();
        if (sm.running) {   // sound level meter screen open
            cJSON *so = cJSON_AddObjectToObject(o, "sound");
            cJSON_AddNumberToObject(so, "dba", std::round(sm.dba * 10) / 10);
            cJSON_AddNumberToObject(so, "cavitation", std::round(sm.cav * 100) / 100);
            cJSON_AddNumberToObject(so, "bearings", std::round(sm.bear * 100) / 100);
            cJSON_AddNumberToObject(so, "impacts", std::round(sm.imp * 100) / 100);
            cJSON_AddBoolToObject(so, "background", sm.bg);
            cJSON_AddBoolToObject(so, "over", sm.over);
            cJSON_AddBoolToObject(so, "too_loud", sm.too_loud);
            cJSON_AddBoolToObject(so, "gain_auto", sm.gain_auto);
            cJSON_AddNumberToObject(so, "gain_db", sm.gain_db);
            cJSON_AddNumberToObject(so, "gain_max_db", sm.gain_max_db);
            cJSON_AddNumberToObject(so, "peak_db", std::round(sm.peak_db * 10) / 10);
            cJSON_AddNumberToObject(so, "proc_us", sm.proc_us);   // process() per block, EMA: total and by parts
            cJSON_AddNumberToObject(so, "proc_fft_us", sm.proc_fft_us);
            cJSON_AddNumberToObject(so, "proc_fine_us", sm.proc_fine_us);
            cJSON_AddNumberToObject(so, "proc_bands_us", sm.proc_bands_us);
            cJSON_AddNumberToObject(so, "proc_max_us", sm.proc_max_us);
            cJSON_AddNumberToObject(so, "heap_open", sm.heap0);   // free internal heap at the first start: before / after buffers / after the microphone driver
            cJSON_AddNumberToObject(so, "heap_bufs", sm.heap_bufs);
            cJSON_AddNumberToObject(so, "heap_mic", sm.heap_mic);
            cJSON_AddNumberToObject(so, "wait_us", sm.wait_us);   // waiting for the microphone per block, EMA
            cJSON_AddNumberToObject(so, "period_us", sm.period_us);   // start to start of two blocks: 64000 if the microphone really runs at 16 kHz
            cJSON_AddNumberToObject(so, "blocks", sm.blocks);
            cJSON_AddNumberToObject(so, "frames", sm.frames);
            cJSON_AddNumberToObject(so, "late", sm.late);
            if (sm.waiting) cJSON_AddNumberToObject(so, "bg_wait", sm.waiting);
            if (sm.learning) cJSON_AddTrueToObject(so, "learning");
        }
        soundtest::State t = soundtest::state();
        if (t.phase != soundtest::IDLE) {
            cJSON *st = cJSON_AddObjectToObject(o, "soundtest");
            cJSON_AddStringToObject(st, "phase", t.phase == soundtest::DONE ? "done" : "running");
            cJSON_AddNumberToObject(st, "current", t.current);
            cJSON_AddNumberToObject(st, "caught", t.caught);
            cJSON_AddBoolToObject(st, "passed", t.passed);
            cJSON_AddStringToObject(st, "reason", t.reason);
            cJSON *a = cJSON_AddArrayToObject(st, "steps");
            for (const auto &x : t.steps) {
                cJSON *e = cJSON_CreateObject();
                cJSON_AddNumberToObject(e, "set", x.set);
                cJSON_AddNumberToObject(e, "got", std::round(x.got * 100) / 100);
                cJSON_AddNumberToObject(e, "hits", x.hits);
                add(a, e);
            }
        }
    }
    if (res.seq) add_metrics(cJSON_AddObjectToObject(o, "metrics"), res, false);
    cJSON *stacks = cJSON_AddObjectToObject(o, "stacks");
    for (const char *n : {"acq", "analysis", "stream", "ui", "input", "httpd", "wifi_mgr", "main", "sys_evt", "tiT", "esp_timer", "wifi", "mdns"}) {
        TaskHandle_t t = xTaskGetHandle(n);
        if (t) cJSON_AddNumberToObject(stacks, n, uxTaskGetStackHighWaterMark(t));
    }
    return send_json(r, to_str(o));
}

esp_err_t h_config_get(httpd_req_t *r) { return send_json(r, settings::config_json(webauth::trusted(r))); }

esp_err_t h_config_post(httpd_req_t *r) {
    std::string body;
    if (!read_body(r, body, 2048)) return bad(r, "too big");
    bool sta = settings::sta();
    std::string pass = settings::ap_pass();
    if (!settings::apply_json(body)) return bad(r, "bad json");
    if (settings::sta() != sta || settings::ap_pass() != pass) net::reload();
    setenv("TZ", settings::tz().c_str(), 1);
    tzset();
    settings::save_now();
    return send_ok(r);
}

esp_err_t h_wifi_get(httpd_req_t *r) {
    Json arr(cJSON_CreateArray());
    for (auto &w : settings::wifi()) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "ssid", w.ssid.c_str());
        cJSON_AddBoolToObject(o, "has_pass", !w.pass.empty());
        add(arr, o);
    }
    return send_json(r, to_str(arr));
}

// Body: [{"ssid":"..","pass":".."|null}] - null keeps the saved password.
esp_err_t h_wifi_post(httpd_req_t *r) {
    std::string body;
    if (!read_body(r, body, 4096)) return bad(r, "too big");
    Json arr(cJSON_Parse(body.c_str()));
    if (!cJSON_IsArray(arr)) { return bad(r, "bad json"); }
    auto old = settings::wifi();
    std::vector<WifiNet> list;
    cJSON *o;
    cJSON_ArrayForEach(o, arr.p) {
        cJSON *s = cJSON_GetObjectItem(o, "ssid"), *p = cJSON_GetObjectItem(o, "pass");
        if (!cJSON_IsString(s) || !s->valuestring[0] || strlen(s->valuestring) > 32) continue;
        WifiNet w{s->valuestring, ""};
        if (cJSON_IsString(p)) {
            if (strlen(p->valuestring) > 64) continue;
            w.pass = p->valuestring;
        } else {
            for (auto &x : old) if (x.ssid == w.ssid) w.pass = x.pass;
        }
        list.push_back(w);
        if (list.size() >= 10) break;
    }
    settings::set_wifi(list);
    settings::save_now();
    net::reload();
    return send_ok(r);
}

esp_err_t h_scan(httpd_req_t *r) { return send_json(r, net::scan_json()); }

// Network mode (Cardputer): the results in pieces, they may run to some kilobytes.
esp_err_t h_net_get(httpd_req_t *r) {
    if (!netscan::AVAILABLE) return bad(r, "not on this device");
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    std::string chunk;
    bool ok = true;
    netscan::json([&](const char *p, size_t n) {
        chunk.append(p, n);
        if (chunk.size() >= 1024) {
            ok = httpd_resp_send_chunk(r, chunk.data(), chunk.size()) == ESP_OK;
            chunk.clear();
        }
        return ok;
    });
    if (ok && !chunk.empty()) ok = httpd_resp_send_chunk(r, chunk.data(), chunk.size()) == ESP_OK;
    if (ok) httpd_resp_send_chunk(r, nullptr, 0);
    return ok ? ESP_OK : ESP_FAIL;
}
// {"action":"wifi"|"hosts"|"subnets"|"ports"|"link"|"stop"|"known"|"forget"|"monitor","on":bool}: the page asks the user first for the active ones.
esp_err_t h_net_post(httpd_req_t *r) {
    if (!netscan::AVAILABLE) return bad(r, "not on this device");
    std::string body;
    if (!read_body(r, body, 256)) return bad(r, "too big");
    Json o(cJSON_Parse(body.c_str()));
    cJSON *a = cJSON_GetObjectItem(o, "action");
    if (!cJSON_IsString(a)) return bad(r, "no action");
    std::string act = a->valuestring;
    bool ok;
    if (act == "known" || act == "forget") {
        cJSON *m = cJSON_GetObjectItem(o, "mac");
        netscan::known(cJSON_IsString(m) ? m->valuestring : "", act == "forget");
        ok = true;
    } else if (act == "monitor") {
        netscan::monitor(cJSON_IsTrue(cJSON_GetObjectItem(o, "on")) && netscan::summary().joined);
        ok = true;
    } else if (act == "stop") {
        netscan::stop();
        ok = true;
    } else if (act == "wifi" || act == "hosts" || act == "subnets" || act == "ports" || act == "link") {
        ok = netscan::request(act == "wifi" ? netscan::WIFI : act == "hosts" ? netscan::HOSTS : act == "subnets" ? netscan::SUBNETS
                              : act == "ports" ? netscan::PORTS : netscan::LINK);
    } else {
        return bad(r, "unknown action");
    }
    return send_json(r, ok ? "{\"ok\":true}" : "{\"ok\":false,\"busy\":true}");
}

esp_err_t h_profiles_get(httpd_req_t *r) { return send_json(r, settings::profiles()); }

esp_err_t h_profiles_post(httpd_req_t *r) {
    std::string body;
    if (!read_body(r, body, 4096)) return bad(r, "too big");
    if (!settings::set_profiles(body)) return bad(r, "bad json or too big");
    settings::save_now();
    return send_ok(r);
}

// Bridge voyage log: oldest first.

// GET /api/records: the manual measurements of the stick (hold the blue button on the first page of an instrument), newest first.
// "ts" is the unix time when the stick knew it, else 0: then the page works it out from "up" (seconds since the start of the stick that took it)
// and "boot" (which start): when "boot" equals the answer's "boot", the stick has not been switched off since, and ts = now - (answer.up - up).
esp_err_t h_records(httpd_req_t *r) {
    static const char *const SN[] = {"vib", "rpm", "snd", "mag"};
    static const char *const UN[] = {"mm/s", "rpm", "dB(A)", "G"};
    records::Rec *rs = new (std::nothrow) records::Rec[records::MAX];
    if (!rs) return bad(r, "no memory");
    int n = records::list(rs, records::MAX);
    Json o(cJSON_CreateObject());
    cJSON_AddNumberToObject(o, "boot", records::boot_id());
    cJSON_AddNumberToObject(o, "up", double(esp_timer_get_time() / 1000000));
    cJSON_AddNumberToObject(o, "max", records::MAX);
    cJSON *arr = cJSON_AddArrayToObject(o, "list");
    for (int i = 0; i < n; ++i) {
        const records::Rec &c = rs[i];
        if (c.sensor > 3) continue;
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "id", c.id);
        cJSON_AddNumberToObject(e, "boot", c.boot);
        cJSON_AddNumberToObject(e, "up", c.up_s);
        cJSON_AddNumberToObject(e, "ts", double(c.epoch));
        cJSON_AddStringToObject(e, "sensor", SN[c.sensor]);
        cJSON_AddStringToObject(e, "unit", UN[c.sensor]);
        cJSON_AddNumberToObject(e, "n", c.n);
        cJSON_AddNumberToObject(e, "seconds", c.seconds);
        cJSON_AddNumberToObject(e, "value", c.value);
        if (c.sensor == 3) cJSON_AddNumberToObject(e, "value_ut", c.value * 100.0);
        cJSON_AddNumberToObject(e, "sd", c.sd);
        cJSON_AddNumberToObject(e, "min", c.vmin);
        cJSON_AddNumberToObject(e, "max", c.vmax);
        cJSON_AddBoolToObject(e, "added", c.flags & records::F_ADDED);
        cJSON_AddBoolToObject(e, "zeroed", c.flags & records::F_ZEROED);
        if (c.sensor == 0) {
            cJSON *ax = cJSON_AddArrayToObject(e, "axes");
            for (int a = 0; a < 3; ++a) {   // objects like the measurement's own axes (the page reads .v): the mm/s RMS of the axis
                cJSON *q = cJSON_CreateObject();
                cJSON_AddNumberToObject(q, "v", c.axes[a]);
                cJSON_AddItemToArray(ax, q);
            }
            if (c.axis_used < 3) cJSON_AddNumberToObject(e, "axis_used", c.axis_used);
        } else if (c.sensor == 2) {
            cJSON *s = cJSON_AddObjectToObject(e, "snd");
            cJSON_AddNumberToObject(s, "cavitation", c.mean[1]), cJSON_AddNumberToObject(s, "bearings", c.mean[2]), cJSON_AddNumberToObject(s, "impacts", c.mean[3]);
        } else if (c.sensor == 1) {
            cJSON *s = cJSON_AddObjectToObject(e, "rpm");
            cJSON_AddNumberToObject(s, "revs", c.extra[0]), cJSON_AddNumberToObject(s, "spread", c.extra[1]);
            cJSON_AddBoolToObject(s, "echo", c.flags & records::F_ECHO);
        } else {
            cJSON *s = cJSON_AddObjectToObject(e, "mag");
            cJSON_AddNumberToObject(s, "b", c.mean[0]), cJSON_AddNumberToObject(s, "x", c.mean[1]), cJSON_AddNumberToObject(s, "y", c.mean[2]), cJSON_AddNumberToObject(s, "z", c.mean[3]);
            cJSON_AddNumberToObject(s, "ac", c.mean[4]), cJSON_AddNumberToObject(s, "hz", c.mean[5]);
            cJSON_AddBoolToObject(s, "ac_type", c.flags & records::F_AC);
            cJSON_AddBoolToObject(s, "sat", c.flags & records::F_SAT);
        }
        cJSON_AddItemToArray(arr, e);
    }
    delete[] rs;
    return send_json(r, to_str(o));
}

esp_err_t h_control(httpd_req_t *r) {
    std::string body;
    if (!read_body(r, body, 256)) return bad(r, "too big");
    Json o(cJSON_Parse(body.c_str()));
    cJSON *a = cJSON_GetObjectItem(o, "action");
    std::string act = cJSON_IsString(a) ? a->valuestring : "";
    cJSON *sec = cJSON_GetObjectItem(o, "seconds");
    float seconds = cJSON_IsNumber(sec) ? float(sec->valuedouble) : 10.0f;
    bool on = cJSON_IsTrue(cJSON_GetObjectItem(o, "on"));
    cJSON *jh = cJSON_GetObjectItem(o, "heel"), *jt = cJSON_GetObjectItem(o, "trim");
    float heel = cJSON_IsNumber(jh) ? float(jh->valuedouble) : 0, trim = cJSON_IsNumber(jt) ? float(jt->valuedouble) : 0;
    // The Bridge takes the mean of the last seconds: say so instead of dropping the command silently.
    if ((act == "bridge_zero" || act == "bridge_cal_level" || act == "bridge_cal_turn") && bridge::state().seconds < 12)
        return bad(r, "too early: less than 12 s of data");
    if (act == "freeze") analysis::freeze(true);
    else if (act == "run") analysis::freeze(false), analysis::restart();
    else if (act == "restart") analysis::restart();
    else if (act == "bg_record") analysis::bg_record(seconds);
    else if (act == "bg_clear") analysis::bg_clear();
    else if (act == "bg_sub") analysis::bg_subtract(on);
    else if (act == "meas_start") {   // the card's measurement: {sensor: vib|rpm|snd|mag, kind: unit|motor, count: s, window: s}
        cJSON *js = cJSON_GetObjectItem(o, "sensor"), *jk = cJSON_GetObjectItem(o, "kind"), *jc = cJSON_GetObjectItem(o, "count"), *jw = cJSON_GetObjectItem(o, "window");
        std::string sn = cJSON_IsString(js) ? js->valuestring : "";
        meas::Sensor ms = sn == "vib" ? meas::VIB : sn == "rpm" ? meas::RPM : sn == "snd" ? meas::SND : sn == "mag" ? meas::MAG : meas::SENSORS;
        if (ms == meas::SENSORS) return bad(r, "no such sensor");
        if ((ms == meas::VIB && !board::HAS_VIBRO) || (ms == meas::RPM && !tacho::AVAILABLE) || (ms == meas::MAG && !mag::AVAILABLE)) return bad(r, "not on this device");
        if (board::HAS_VIBRO && (guide::state().step == guide::COUNT || guide::state().step == guide::MEASURE)) return bad(r, "measuring");
        const bool motor = cJSON_IsString(jk) && !strcmp(jk->valuestring, "motor");
        if (!meas::start(ms, motor ? meas::K_MOTOR : meas::K_UNIT, cJSON_IsNumber(jc) ? jc->valueint : 0, cJSON_IsNumber(jw) ? jw->valueint : 0, esp_timer_get_time())) return bad(r, "not now");
        static const int FN[] = {0, 1, 2, 6};   // the function of the sensor: its screen turns the sensor on
        ui::show_func(FN[ms], true);
    }
    else if (act == "meas_cancel") meas::cancel();
    else if (act == "rec_delete" || act == "rec_added") {   // a manual measurement of the stick: {id}
        cJSON *ji = cJSON_GetObjectItem(o, "id");
        if (!cJSON_IsNumber(ji) || ji->valuedouble < 1) return bad(r, "no such record");
        const uint32_t id = uint32_t(ji->valuedouble);
        if (!(act == "rec_delete" ? records::remove(id) : records::mark_added(id))) return bad(r, "no such record");
    }
    else if (act == "func" || act == "page") {   // "seconds" carries the number
        if (meas::active()) return bad(r, "measuring");
        // A countdown or a measurement is not given up because a page on a phone (or another client) switches the stick's screen:
        // it ends by itself, or by the stick'"'"'s own buttons, or by "guide_cancel".
        if (board::HAS_VIBRO && (guide::state().step == guide::COUNT || guide::state().step == guide::MEASURE)) return bad(r, "measuring");
        if (act == "func") ui::show_func(int(seconds), true);
        else ui::show_page(int(seconds));
    }
    else if (act.rfind("guide_", 0) == 0) {    // the step-by-step measurement (stick): "seconds" carries the choice
        if (!board::HAS_VIBRO) return bad(r, "not on this device");
        int64_t now = esp_timer_get_time();
        if (act == "guide_timer") { guide::timer(int(seconds)); return send_ok(r); }
        if (act == "guide_reset") guide::reset();
        else if (act == "guide_point") { if (!guide::point(int(seconds))) return bad(r, "not now"); }
        else if (act == "guide_units") { if (!guide::set_units(int(seconds))) return bad(r, "not now"); }
        else if (act == "guide_mode") { if (!guide::set_mode(seconds != 0)) return bad(r, "not now"); }   // 1 = quick, 1 point; 0 = full
        else if (act == "guide_cancel") guide::cancel();
        else if (act != "guide_take" || seconds < 0 || seconds >= guide::O_NONE || !guide::choose(guide::Opt(int(seconds)), now)) return bad(r, "not now");
        ui::show_page(18);
    }
    else if (act == "pump_mag") { guide::mag_skip(seconds != 0); }   // "seconds" 1 = no magnetometer record needed in this walk
    else if (act == "bridge_mode") {   // the Bridge mode of the stick: "seconds" 1 = on, 0 = off
        if (board::CARDPUTER) return bad(r, "not on this device");
        if (seconds != 0 && board::HAS_VIBRO && (guide::state().step == guide::COUNT || guide::state().step == guide::MEASURE)) return bad(r, "measuring");
        ui::bridge_mode(seconds != 0);
    }
    else if (act == "bridge_zero") bridge::zero(heel, trim);
    else if (act == "bridge_unzero") bridge::unzero();
    else if (act == "bridge_here") bridge::zero_here();
    else if (act == "bridge_cal_level") bridge::cal_level();
    else if (act == "bridge_cal_turn") {
        if (!bridge::cal_turn(int(seconds))) return bad(r, "step 1 first");
    }
    else if (act == "sound_bg") soundmeter::background_toggle();
    else if (act == "sound_gain") soundmeter::set_gain(seconds < 0 ? -1 : int(seconds));   // "seconds": dB, -1 = automatic
    else if (act == "mag_zero" || act == "mag_rec") {
        if (!mag::AVAILABLE || !mag::enabled()) return bad(r, "not on this device");
        if (act == "mag_zero") mag::zero();
        else if (!mag::rec_toggle() && !mag::rec_running() && !mag::state().found) return bad(r, "no sensor");
    }
    else return bad(r, "unknown action");
    return send_ok(r);
}

// Background spectrum: 'B', 3, u16 bins, f32 df, f32 seconds, u32 0, 3*bins f32 (line RMS, g).
esp_err_t h_bg_get(httpd_req_t *r) {
    std::vector<float> line[3];
    float df = 0, secs = 0;
    if (!analysis::bg_get(line, df, secs)) {
        httpd_resp_set_status(r, "204 No Content");
        return httpd_resp_send(r, nullptr, 0);
    }
    size_t bins = line[0].size();
    std::vector<uint8_t> b(16 + bins * 12);
    b[0] = 'B';
    b[1] = 3;
    put<uint16_t>(b, 2, uint16_t(bins));
    put<float>(b, 4, df);
    put<float>(b, 8, secs);
    put<uint32_t>(b, 12, 0);
    for (int a = 0; a < 3; ++a) memcpy(b.data() + 16 + a * bins * 4, line[a].data(), bins * 4);
    httpd_resp_set_type(r, "application/octet-stream");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, reinterpret_cast<const char *>(b.data()), b.size());
}

// GET /api/history?f=0..3&n=600: the last seconds of one function for the graphs (0 magnetometer, 1 vibration, 2 sound, 3 tachometer).
// Answer: 'H', f, u16 n, u16 record size, 2 spare bytes, then n records, oldest first, the last one is the last full second.
// Record formats: history.h; the tachometer: u16 rpm x 10 (0 = no data), at most 180 seconds. 204: nothing kept for that function.
esp_err_t h_history(httpd_req_t *r) {
    char q[48] = {}, v[8];
    int f = -1, n = history::SECS;
    if (httpd_req_get_url_query_str(r, q, sizeof q) == ESP_OK) {
        if (httpd_query_key_value(q, "f", v, sizeof v) == ESP_OK) f = atoi(v);
        if (httpd_query_key_value(q, "n", v, sizeof v) == ESP_OK) n = atoi(v);
    }
    n = std::clamp(n, 1, history::SECS);
    std::vector<uint8_t> tac;   // the tachometer's seconds
    size_t rs = 0;
    if (f == 3 && tacho::AVAILABLE) {
        std::vector<float> h = tacho::state(true).hist;   // 250 ms means, oldest first, 0 = no data
        n = std::min<int>(n, int(h.size() / 4));
        rs = 2;
        tac.assign(size_t(n) * 2, 0);
        for (int i = 0; i < n; ++i) {
            size_t b0 = h.size() - size_t(n - i) * 4;
            float sum = 0;
            int c = 0;
            for (int k = 0; k < 4; ++k) if (h[b0 + k] > 0) sum += h[b0 + k], ++c;
            int val = c ? std::clamp(int(sum / c * 10), 0, 65535) : 0;
            tac[size_t(i) * 2] = uint8_t(val & 255);
            tac[size_t(i) * 2 + 1] = uint8_t(val >> 8);
        }
    } else if (f >= 0 && f <= 2 && history::ready()) {
        rs = history::record_size(f);
    }
    if (!rs || n < 1) {
        httpd_resp_set_status(r, "204 No Content");
        return httpd_resp_send(r, nullptr, 0);
    }
    struct Busy { Busy() { ++s_big_sends; } ~Busy() { --s_big_sends; } } busy;   // the live pictures wait meanwhile
    httpd_resp_set_type(r, "application/octet-stream");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    // byte 6: 1 = the stick is on this function now and keeps its seconds; 0 = it is not, the history is empty and fills only after the function is opened on the stick
    const uint8_t tracked = f == 3 ? uint8_t(tacho::enabled()) : uint8_t(history::tracking(f));
    const uint8_t hdr[8] = {'H', uint8_t(f), uint8_t(n & 255), uint8_t(n >> 8), uint8_t(rs & 255), uint8_t(rs >> 8), tracked, 0};
    if (httpd_resp_send_chunk(r, reinterpret_cast<const char *>(hdr), sizeof hdr) != ESP_OK) return ESP_FAIL;
    if (f == 3) {
        if (httpd_resp_send_chunk(r, reinterpret_cast<const char *>(tac.data()), tac.size()) != ESP_OK) return ESP_FAIL;
    } else {
        constexpr int PART = 40;   // records per piece: 2.4 KB at most, nothing big is held
        std::vector<uint8_t> buf(size_t(PART) * rs);
        for (int first = 0; first < n; first += PART) {
            int cnt = std::min(PART, n - first);
            if (!history::pack(f, n, first, cnt, buf.data())) return ESP_FAIL;
            if (httpd_resp_send_chunk(r, reinterpret_cast<const char *>(buf.data()), size_t(cnt) * rs) != ESP_OK) return ESP_FAIL;
        }
    }
    return httpd_resp_send_chunk(r, nullptr, 0);
}

// Restore a background kept in the browser (the stick keeps it in RAM only).
esp_err_t h_bg_post(httpd_req_t *r) {
    std::string body;
    if (!read_body(r, body, 16 + (cfg::MAX_FFT / 2 + 1) * 12)) return bad(r, "too big");
    if (body.size() < 16 || body[0] != 'B' || body[1] != 3) return bad(r, "bad format");
    uint16_t bins;
    float df, secs;
    memcpy(&bins, body.data() + 2, 2);
    memcpy(&df, body.data() + 4, 4);
    memcpy(&secs, body.data() + 8, 4);
    if (body.size() != 16 + size_t(bins) * 12) return bad(r, "bad size");
    std::vector<float> line[3];
    for (int a = 0; a < 3; ++a) {
        line[a].resize(bins);
        memcpy(line[a].data(), body.data() + 16 + a * bins * 4, bins * 4);
    }
    if (!analysis::bg_put(line, df, secs)) return bad(r, "bad background");
    return send_ok(r);
}

esp_err_t h_vessel_get(httpd_req_t *r) { return send_json(r, settings::vessel()); }

esp_err_t h_vessel_post(httpd_req_t *r) {
    std::string body;
    if (!read_body(r, body, 2600)) return bad(r, "too big");
    if (!settings::set_vessel(body)) return bad(r, "bad json or too big");
    settings::save_now();
    return send_ok(r);
}

int query_int(httpd_req_t *r, const char *key, int def) {
    char q[64], v[16];
    if (httpd_req_get_url_query_str(r, q, sizeof(q)) == ESP_OK && httpd_query_key_value(q, key, v, sizeof(v)) == ESP_OK)
        return atoi(v);
    return def;
}

// Last s seconds of raw samples as CSV: t (s), x, y, z (g).
// Up to 30 s is ~2 MB: sending it takes seconds, so it runs in its own task and
// the server keeps answering the page and the WebSocket meanwhile. One at a time.
struct Capture {
    httpd_req_t *req;
    float *buf;
    int n;
    float rate;
    char head[96];
};
std::atomic<bool> s_capturing{false};

void capture_task(void *arg) {
    Capture *c = static_cast<Capture *>(arg);
    std::string chunk;
    chunk.reserve(8192);
    chunk += c->head;
    char line[96];
    esp_err_t err = ESP_OK;
    for (int i = 0; i < c->n && err == ESP_OK; ++i) {
        int len = snprintf(line, sizeof(line), "%.6f,%.5f,%.5f,%.5f\n", i / c->rate, c->buf[i * 3], c->buf[i * 3 + 1],
                           c->buf[i * 3 + 2]);
        chunk.append(line, len);
        if (chunk.size() > 7800) {
            err = httpd_resp_send_chunk(c->req, chunk.data(), chunk.size());
            chunk.clear();
        }
    }
    if (err == ESP_OK && !chunk.empty()) err = httpd_resp_send_chunk(c->req, chunk.data(), chunk.size());
    if (err == ESP_OK) httpd_resp_send_chunk(c->req, nullptr, 0);
    else httpd_sess_trigger_close(s_server, httpd_req_to_sockfd(c->req));
    httpd_req_async_handler_complete(c->req);
    free(c->buf);
    delete c;
    s_capturing = false;
    vTaskDelete(nullptr);
}

esp_err_t h_capture(httpd_req_t *r) {
    if (!board::HAS_VIBRO) return bad(r, "not on this device");
    int secs = std::clamp(query_int(r, "s", 10), 1, cfg::MAX_CAPTURE_S);
    int ch = acq::main_ch();
    acq::Status st = acq::status(ch);
    if (!st.running) return bad(r, "sensor is not running");
    bool idle = false;
    if (!s_capturing.compare_exchange_strong(idle, true)) {
        httpd_resp_set_status(r, "503 Service Unavailable");
        return httpd_resp_sendstr(r, "busy: another CSV is being sent");
    }
    float rate = acq::rate(ch);
    uint32_t session = acq::session(ch);
    uint64_t head = acq::head(ch);
    int n = int(std::min<uint64_t>(head, uint64_t(secs * rate)));
    float *buf = n > 0 ? static_cast<float *>(heap_caps_malloc(size_t(n) * 3 * sizeof(float), board::big_caps())) : nullptr;
    if (!buf || !acq::copy(ch, head - n, n, buf, session)) {
        const char *why = buf || n <= 0 ? "no data yet" : "no memory";
        free(buf);
        s_capturing = false;
        return bad(r, why);
    }
    httpd_resp_set_type(r, "text/csv; charset=utf-8");
    // Header strings must outlive this handler: the async copy keeps pointers to them.
    static char disp[96];
    time_t now = time(nullptr);
    tm t;
    localtime_r(&now, &t);
    char stamp[24];
    strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &t);
    snprintf(disp, sizeof(disp), "attachment; filename=\"vibro-raw-%s.csv\"", stamp);
    httpd_resp_set_hdr(r, "Content-Disposition", disp);
    Capture *c = new Capture{nullptr, buf, n, rate, {}};
    snprintf(c->head, sizeof(c->head), "# %s, %.3f Hz, +-%d g\nt_s,x_g,y_g,z_g\n", st.info.name, rate, st.info.range_g);
    if (httpd_req_async_handler_begin(r, &c->req) != ESP_OK) {
        free(buf);
        delete c;
        s_capturing = false;
        return bad(r, "no memory");
    }
    if (xTaskCreate(capture_task, "csv", 6144, c, 3, nullptr) != pdPASS) {
        httpd_req_async_handler_complete(c->req);
        free(buf);
        delete c;
        s_capturing = false;
        return ESP_FAIL;
    }
    return ESP_OK;
}


// The raw recording of the Magnetometer as CSV (kept in PSRAM until the next recording or a restart).
esp_err_t h_mag_csv(httpd_req_t *r) {
    mag::State m = mag::state();
    if (!mag::AVAILABLE || !m.rec_have) return bad(r, "no recording");
    httpd_resp_set_type(r, "text/csv; charset=utf-8");
    static char disp[96];
    time_t now = time(nullptr);
    tm t;
    localtime_r(&now, &t);
    char stamp[24];
    strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &t);
    snprintf(disp, sizeof(disp), "attachment; filename=\"kamerton-mag-%s.csv\"", stamp);
    httpd_resp_set_hdr(r, "Content-Disposition", disp);
    std::string chunk = mag::rec_csv_head();
    uint32_t next = 0;
    esp_err_t err = ESP_OK;
    while (err == ESP_OK) {
        if (mag::rec_csv_rows(chunk, next, 60) == 0) break;
        if (chunk.size() >= 3000) {
            err = httpd_resp_send_chunk(r, chunk.data(), chunk.size());
            chunk.clear();
        }
    }
    if (err == ESP_OK && !chunk.empty()) err = httpd_resp_send_chunk(r, chunk.data(), chunk.size());
    if (err == ESP_OK) return httpd_resp_send_chunk(r, nullptr, 0);
    httpd_sess_trigger_close(s_server, httpd_req_to_sockfd(r));
    return ESP_FAIL;
}

// The stick screen as a 24-bit BMP. ?page=0..3 switches the screen first.
esp_err_t h_screen(httpd_req_t *r) {
#ifdef KMTN_MAG_BOOT_TEST
    if (int sim = query_int(r, "sim", -1); sim >= 0) mag::test_sim(sim);
    // Test build only: drive the step-by-step measurement without the password (g = the choice, gt = the countdown seconds).
    if (int gt = query_int(r, "gt", -1); gt >= 0) guide::timer(gt);
    if (int g = query_int(r, "g", -1); g >= 0) { if (g == 99) guide::cancel(); else guide::choose(guide::Opt(g), esp_timer_get_time()); }
#endif
    int page = query_int(r, "page", -1);
    if (page >= 0 && !(board::HAS_VIBRO && (guide::state().step == guide::COUNT || guide::state().step == guide::MEASURE))) {   // not in the middle of a measurement
        ui::show_page(page);
        vTaskDelay(pdMS_TO_TICKS(1200));            // let the UI task draw it
    }
    // Streamed row by row: a whole 24-bit copy (97 KB) does not fit on boards without PSRAM.
    httpd_resp_set_type(r, "image/bmp");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    bool ok = true, head = false;
    std::vector<uint8_t> line;
    ui::snapshot_rows([&](const uint8_t *px, int w, int h, int y) {
        int row = (w * 3 + 3) & ~3;
        if (!head) {
            uint8_t b[54] = {};
            auto u32 = [&](int at, uint32_t v) { memcpy(b + at, &v, 4); };
            b[0] = 'B';
            b[1] = 'M';
            u32(2, 54 + uint32_t(row) * h);
            u32(10, 54);
            u32(14, 40);
            u32(18, w);
            u32(22, uint32_t(-h));                      // top-down rows
            b[26] = 1;
            b[28] = 24;
            u32(34, uint32_t(row) * h);
            ok = httpd_resp_send_chunk(r, reinterpret_cast<const char *>(b), 54) == ESP_OK;
            line.assign(row, 0);
            head = true;
        }
        for (int x = 0; x < w && ok; ++x) {
            uint8_t c = px[x];                          // RGB332
            uint8_t *d = &line[x * 3];
            d[2] = uint8_t((c >> 5) * 255 / 7);
            d[1] = uint8_t(((c >> 2) & 7) * 255 / 7);
            d[0] = uint8_t((c & 3) * 85);
        }
        if (ok) ok = httpd_resp_send_chunk(r, reinterpret_cast<const char *>(line.data()), line.size()) == ESP_OK;
        return ok;
    });
    if (!head) return bad(r, "no screen");
    return httpd_resp_send_chunk(r, nullptr, 0);
}

#if defined(BOARD_CARDPUTER)
// microSD recordings: GET /api/sd/list (JSON), GET /api/sd/file?name=<file>, POST /api/sd/rec?on=1|0.
esp_err_t h_sd_list(httpd_req_t *r) {
    Json a(cJSON_CreateArray());
    bool used = sdcard::use();
    if (DIR *d = used ? opendir("/sd/Vibroscope/rec") : nullptr) {
        while (dirent *e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            std::string path = std::string("/sd/Vibroscope/rec/") + e->d_name;
            struct stat st = {};
            stat(path.c_str(), &st);
            cJSON *f = cJSON_CreateObject();
            cJSON_AddStringToObject(f, "name", e->d_name);
            cJSON_AddNumberToObject(f, "size", double(st.st_size));
            add(a, f);
        }
        closedir(d);
    }
    if (used) sdcard::release();
    return send_json(r, to_str(a));
}

esp_err_t h_sd_file(httpd_req_t *r) {
    char q[96] = {}, name[64] = {};
    if (httpd_req_get_url_query_str(r, q, sizeof(q)) != ESP_OK || httpd_query_key_value(q, "name", name, sizeof(name)) != ESP_OK)
        return bad(r, "name?");
    for (const char *c = name; *c; ++c)
        if (!(isalnum((unsigned char)*c) || *c == '-' || *c == '_' || *c == '.') || (c[0] == '.' && c[1] == '.')) return bad(r, "bad name");
    std::string path = std::string("/sd/Vibroscope/rec/") + name;
    if (!sdcard::use()) return bad(r, "no SD card");
    FILE *f = fopen(path.c_str(), "r");
    if (!f) { sdcard::release(); return bad(r, "no such file"); }
    httpd_resp_set_type(r, "text/csv; charset=utf-8");
    static char disp[96];
    snprintf(disp, sizeof(disp), "attachment; filename=\"%s\"", name);
    httpd_resp_set_hdr(r, "Content-Disposition", disp);
    static char buf[1024];
    size_t n;
    esp_err_t e = ESP_OK;
    while (e == ESP_OK && (n = fread(buf, 1, sizeof(buf), f)) > 0) e = httpd_resp_send_chunk(r, buf, n);
    fclose(f);
    sdcard::release();
    return e == ESP_OK ? httpd_resp_send_chunk(r, nullptr, 0) : e;
}

esp_err_t h_sd_rec(httpd_req_t *r) {
    bool on = query_int(r, "on", 1) != 0;
    std::string err;
    if (on && !sdcard::rec_start(err, true)) return bad(r, err.c_str());
    if (!on) sdcard::rec_stop();
    return httpd_resp_sendstr(r, "{\"ok\":true}");
}
#endif

// Latest averaged spectra as CSV: f (Hz), acceleration and velocity per axis.
esp_err_t h_spectrum(httpd_req_t *r) {
    analysis::Result res = analysis::latest(true);
    if (!res.seq) return bad(r, "no data yet");
    httpd_resp_set_type(r, "text/csv; charset=utf-8");
    httpd_resp_set_hdr(r, "Content-Disposition", "attachment; filename=\"vibro-spectrum.csv\"");
    std::string chunk;
    char line[160];
    snprintf(line, sizeof(line), "# N=%d, df=%.4f Hz, averages=%d, line RMS\nf_hz,ax_g,ay_g,az_g,vx_mms,vy_mms,vz_mms\n",
             res.n, res.df, res.averages);
    chunk += line;
    size_t bins = res.spectrum[0].size();
    for (size_t k = 1; k < bins; ++k) {
        float f = k * res.df;
        float w = 9806.65f / (2 * 3.14159265f * f);
        int len = snprintf(line, sizeof(line), "%.4f,%.6g,%.6g,%.6g,%.6g,%.6g,%.6g\n", f, res.spectrum[0][k],
                           res.spectrum[1][k], res.spectrum[2][k], res.spectrum[0][k] * w, res.spectrum[1][k] * w,
                           res.spectrum[2][k] * w);
        chunk.append(line, len);
        if (chunk.size() > 7800) {
            if (httpd_resp_send_chunk(r, chunk.data(), chunk.size()) != ESP_OK) return ESP_FAIL;
            chunk.clear();
        }
    }
    if (!chunk.empty()) httpd_resp_send_chunk(r, chunk.data(), chunk.size());
    return httpd_resp_send_chunk(r, nullptr, 0);
}

esp_err_t h_log(httpd_req_t *r) {
    std::string s = log_ring::dump();
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    return httpd_resp_send(r, s.data(), s.size());
}

void restart_soon() {
    settings::save_now();
    static esp_timer_handle_t t = nullptr;
    if (!t) {
        esp_timer_create_args_t a = {};
        a.callback = [](void *) { esp_restart(); };
        a.name = "restart";
        esp_timer_create(&a, &t);
    }
    if (t) esp_timer_start_once(t, 1500000);
}

// {"t": seconds since 1970}: the phone tells the time. Without an RTC the stick has none of its own.
bool take_time(const std::string &body) {
    Json j(cJSON_Parse(body.c_str()));
    cJSON *t = j.p ? cJSON_GetObjectItem(j.p, "t") : nullptr;
    if (!cJSON_IsNumber(t) || t->valuedouble < 1700000000.0 || t->valuedouble > 4100000000.0) return false;
    idle::set_time(int64_t(t->valuedouble));
    return true;
}

esp_err_t h_ping(httpd_req_t *r) {   // an open page says it is still there: keeps the stick awake for a while, never wakes it
    idle::keepalive();
    std::string body;
    if (r->content_len && read_body(r, body, 256)) take_time(body);
    return send_ok(r);
}

esp_err_t h_time(httpd_req_t *r) {
    std::string body;
    if (!read_body(r, body, 256) || !take_time(body)) return bad(r, "bad time");
    return send_ok(r);
}

esp_err_t h_wake(httpd_req_t *r) {
    idle::touch();
    return send_ok(r);
}

esp_err_t h_reboot(httpd_req_t *r) {
    send_ok(r);
    restart_soon();
    return ESP_OK;
}

// Looks for the board mark (board.h) in the image as it comes in, across the pieces.
struct BoardMark {
    char tail[48] = {};          // the text being read after the prefix, or the prefix's start
    size_t n = 0;
    bool other = false, found = false;
    void feed(const char *p, size_t len) {
        static const char own[] = BOARD_MARK;
        constexpr size_t PREFIX = 11;   // "KMTN-BOARD="
        for (size_t i = 0; i < len && !found; ++i) {
            char c = p[i];
            if (n < PREFIX) {
                n = c == own[n] ? n + 1 : c == own[0] ? 1 : 0;
                continue;
            }
            if (n - PREFIX >= sizeof(tail) - 1) { n = 0; continue; }   // not a mark after all
            tail[n++ - PREFIX] = c;
            if (c != ';') continue;
            tail[n - PREFIX] = 0;
            found = true;
            other = strcmp(tail, own + PREFIX) != 0;
        }
    }
};

// Firmware update: raw .bin in the body: a new kamerton.bin or any other
// application image for the stick. The new image boots on
// probation and is kept after a minute of normal work (rollback otherwise).
esp_err_t h_ota(httpd_req_t *r) {
    const esp_partition_t *part = esp_ota_get_next_update_partition(nullptr);
    if (!part || r->content_len < 100000 || r->content_len > part->size) return bad(r, "wrong file size");
    // An update during the first seconds of a fresh firmware: it works well enough to get here.
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY)
        esp_ota_mark_app_valid_cancel_rollback();
    // Without PSRAM: erase as the file comes in. Erasing 2 MB at once stops Wi-Fi for long, and its few buffers overflow.
    esp_ota_handle_t h;
    if (esp_ota_begin(part, board::HAS_PSRAM ? size_t(r->content_len) : size_t(OTA_WITH_SEQUENTIAL_WRITES), &h) != ESP_OK)
        return bad(r, "ota begin failed");
    const bool was_frozen = analysis::frozen();
    struct Busy {   // the radio stays awake, the live streams stop
        Busy() { s_updating = true; esp_wifi_set_ps(WIFI_PS_NONE); }
        ~Busy() { s_updating = false; esp_wifi_set_ps(WIFI_PS_MIN_MODEM); }
    } busy;
    analysis::freeze(true);
    char *buf = static_cast<char *>(malloc(4096));
    size_t left = r->content_len;
    bool ok = buf != nullptr;
    int silent = 0;   // the phone went away: give up, or this handler would block the whole web server for good
    BoardMark mark;
    while (ok && left) {
        int n = httpd_req_recv(r, buf, std::min<size_t>(left, 4096));
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++silent < 6) continue;   // 6 x 5 s of silence (recv_wait_timeout)
            ok = false;
            break;
        }
        silent = 0;
        if (n <= 0 || esp_ota_write(h, buf, n) != ESP_OK) { ok = false; break; }
        mark.feed(buf, n);
        left -= n;
    }
    free(buf);
    if (!ok) {
        esp_ota_abort(h);
        analysis::freeze(was_frozen);
        ESP_LOGW(TAG, "Update broke off, %u KB left", unsigned(left / 1024));
        return bad(r, "upload failed");
    }
    if (mark.other) {
        esp_ota_abort(h);
        analysis::freeze(was_frozen);
        ESP_LOGW(TAG, "Update refused: firmware of %s", mark.tail);
        return bad(r, "this firmware is for another device");
    }
    if (esp_ota_end(h) != ESP_OK || esp_ota_set_boot_partition(part) != ESP_OK) {
        analysis::freeze(was_frozen);
        return bad(r, "image invalid");
    }
    ESP_LOGI(TAG, "Update written to %s, restarting", part->label);
    send_ok(r);
    restart_soon();
    return ESP_OK;
}

// Unknown address (captive portal checks of phones): send them to the panel.
esp_err_t h_404(httpd_req_t *r, httpd_err_code_t) {
    // The address the request came to: 192.168.4.1 in the own network, another one on the ship's Wi-Fi.
    char url[40] = "http://192.168.4.1/";
    sockaddr_storage sa = {};
    socklen_t sl = sizeof sa;
    if (getsockname(httpd_req_to_sockfd(r), reinterpret_cast<sockaddr *>(&sa), &sl) == 0) {
        const uint8_t *ip = nullptr;
        if (sa.ss_family == AF_INET) ip = reinterpret_cast<uint8_t *>(&reinterpret_cast<sockaddr_in *>(&sa)->sin_addr);
#if CONFIG_LWIP_IPV6
        else if (sa.ss_family == AF_INET6) {   // an IPv4 address inside an IPv6 one; a real IPv6 address keeps the default
            const uint8_t *a = reinterpret_cast<uint8_t *>(&reinterpret_cast<sockaddr_in6 *>(&sa)->sin6_addr);
            if (a[10] == 0xFF && a[11] == 0xFF) ip = a + 12;
        }
#endif
        if (ip && ip[0]) snprintf(url, sizeof url, "http://%u.%u.%u.%u/", ip[0], ip[1], ip[2], ip[3]);
    }
    httpd_resp_set_status(r, "302 Found");
    httpd_resp_set_hdr(r, "Location", url);
    return httpd_resp_send(r, nullptr, 0);
}
}  // namespace

bool busy() { return s_updating || s_capturing; }

static std::atomic<int64_t> s_last_req{0};
int64_t last_request_us() { return s_last_req.load(); }

int clients() {
    std::lock_guard<std::mutex> l(s_ws_mu);
    return int(s_ws.size());
}

int64_t state_seen_us() { return s_last_state.load(); }
std::string page_addr() { std::lock_guard<std::mutex> l(s_addr_mu); return page_open() ? s_page_addr : std::string(); }

bool page_open() {
    const int64_t t = s_last_state.load();
    return t != 0 && esp_timer_get_time() - t < 6000000;
}

void start() {
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.stack_size = 8192;
    c.max_uri_handlers = 44;
    c.max_open_sockets = std::min(board::HAS_PSRAM ? 10 : 8, CONFIG_LWIP_MAX_SOCKETS - 4);   // 3 go to the server itself, 1 to DNS
    c.lru_purge_enable = true;
    c.recv_wait_timeout = 5;    // one task serves everybody: a silent client holds it at most this long (the update waits for 6 of them)
    c.send_wait_timeout = 5;    // per send() call of a page: a phone that takes nothing for 5 s is dropped
    c.core_id = 0;
    if (httpd_start(&s_server, &c) != ESP_OK) {
        ESP_LOGE(TAG, "Web server failed to start");
        return;
    }
    // secret: only for the own network or after a login (webauth.h)
    struct Route { const char *uri; httpd_method_t m; esp_err_t (*fn)(httpd_req_t *); bool ws, secret; };
    static const Route routes[] = {
        {"/", HTTP_GET, h_index, false, false},
        {"/uplot.js", HTTP_GET, h_uplot_js, false, false},
        {"/i18n.js", HTTP_GET, h_i18n_js, false, false},
        {"/uplot.css", HTTP_GET, h_uplot_css, false, false},
        {"/icon.png", HTTP_GET, h_icon, false, false},
        {"/apple-touch-icon.png", HTTP_GET, h_icon, false, false},
        {"/manifest.json", HTTP_GET, h_manifest, false, false},
        {"/ws", HTTP_GET, h_ws, true, false},
        {"/api/auth", HTTP_GET, webauth::h_auth, false, false},
        {"/api/login", HTTP_POST, webauth::h_login, false, false},
        {"/api/state", HTTP_GET, h_state, false, false},
        {"/api/config", HTTP_GET, h_config_get, false, false},
        {"/api/config", HTTP_POST, h_config_post, false, true},
        {"/api/wifi", HTTP_GET, h_wifi_get, false, true},
        {"/api/wifi", HTTP_POST, h_wifi_post, false, true},
        {"/api/scan", HTTP_GET, h_scan, false, true},
        {"/api/net", HTTP_GET, h_net_get, false, true},
        {"/api/net", HTTP_POST, h_net_post, false, true},
        {"/api/profiles", HTTP_GET, h_profiles_get, false, false},
        {"/api/profiles", HTTP_POST, h_profiles_post, false, true},
        {"/api/control", HTTP_POST, h_control, false, true},
        {"/api/background", HTTP_GET, h_bg_get, false, false},
        {"/api/background", HTTP_POST, h_bg_post, false, true},
        {"/api/vessel", HTTP_GET, h_vessel_get, false, false},
        {"/api/vessel", HTTP_POST, h_vessel_post, false, true},
        {"/api/capture.csv", HTTP_GET, h_capture, false, false},
        {"/api/mag.csv", HTTP_GET, h_mag_csv, false, false},
        {"/api/history", HTTP_GET, h_history, false, false},
        {"/api/records", HTTP_GET, h_records, false, false},
#ifdef KMTN_MAG_BOOT_TEST
        {"/api/screen.bmp", HTTP_GET, h_screen, false, false},   // test build: no password, to look at the screens
#else
        {"/api/screen.bmp", HTTP_GET, h_screen, false, true},
#endif
        {"/api/spectrum.csv", HTTP_GET, h_spectrum, false, false},
#if defined(BOARD_CARDPUTER)
        {"/api/sd/list", HTTP_GET, h_sd_list, false, false},
        {"/api/sd/file", HTTP_GET, h_sd_file, false, false},
        {"/api/sd/rec", HTTP_POST, h_sd_rec, false, true},
#endif
        {"/api/log", HTTP_GET, h_log, false, true},
        {"/api/ping", HTTP_POST, h_ping, false, true},
        {"/api/wake", HTTP_POST, h_wake, false, true},
        {"/api/time", HTTP_POST, h_time, false, true},
        {"/api/reboot", HTTP_POST, h_reboot, false, true},
        {"/api/ota", HTTP_POST, h_ota, false, true},
    };
    for (auto &rt : routes) {   // static: the handlers keep pointers into it
        httpd_uri_t u = {};
        u.uri = rt.uri;
        u.method = rt.m;
        u.is_websocket = rt.ws;
        // Out of memory in a handler: drop this connection (the page asks again) instead of restarting the device.
        u.user_ctx = const_cast<Route *>(&rt);
        u.handler = [](httpd_req_t *r) -> esp_err_t {
#if CONFIG_HEAP_POISONING_COMPREHENSIVE
            // Debug builds: log every request, to see what ran before a corruption.
            ESP_LOGI("req", "%s %s", r->method == HTTP_GET ? "GET" : "POST", r->uri);
#endif
            try {
                const Route &rt = *static_cast<const Route *>(r->user_ctx);
                s_last_req = esp_timer_get_time();
                if ((r->method != HTTP_GET && strcmp(r->uri, "/api/ping") != 0 && strcmp(r->uri, "/api/time") != 0) || strcmp(r->uri, "/") == 0) idle::touch();   // the phone is used (its polling does not count)
                esp_err_t refused;
                return webauth::allowed(r, rt.secret, refused) ? rt.fn(r) : refused;
            } catch (const std::bad_alloc &) {
                ESP_LOGW(TAG, "Not enough memory for %s", r->uri);
                return ESP_FAIL;
            }
        };
#ifdef CONFIG_HTTPD_WS_POST_HANDSHAKE_CB_SUPPORT
        if (rt.ws) u.ws_post_handshake_cb = ws_post_handshake;
#endif
        httpd_register_uri_handler(s_server, &u);
    }
    httpd_register_err_handler(s_server, HTTPD_404_NOT_FOUND, h_404);
    if (xTaskCreatePinnedToCore(stream_task, "stream", 7168, nullptr, 5, nullptr, 0) != pdPASS)
        ESP_LOGE(TAG, "No memory for the stream task");
    ESP_LOGI(TAG, "Web panel ready");
}
}  // namespace web
