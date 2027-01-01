#include "ui.h"

#include <M5Unified.h>
#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

#include "acq.h"
#include "analysis.h"
#include "board.h"
#include "bridge.h"
#include "bridge_mode.h"
#include "bus.h"
#include "config.h"
#include "mag.h"
#include "mag_text.h"
#include "mag_pages.h"
#include "funcs.h"
#include "names.h"
#include "soundmeter.h"
#include "soundtest.h"
#include "fonts/font_14.h"
#include "fonts/font_18.h"
#include "fonts/font_26.h"
#include "fonts/font_44.h"
#include "net.h"
#include "guide.h"
#include "meas.h"
#include "records.h"
#include "guide_art.h"
#include "guide_text.h"
#include "history.h"
#include "idle.h"
#include "idle_text.h"
#include "keyboard.h"
#include "netscan.h"
#include "orient.h"
#include "power.h"
#include "safe_boot.h"
#include "sdcard.h"
#include "settings.h"
#include "snd_scale.h"
#include "tacho.h"
#include "web.h"

namespace ui {
namespace {
const char *TAG = "ui";

// Exact RGB332 levels (R,G: 0 36 73 109 146 182 219 255; B: 0 85 170 255).
constexpr uint32_t BG = 0x000000u, SURF = 0x242455u, TEXT = 0xFFFFFFu, MUTED = 0x9292AAu, DIM = 0x494955u;
constexpr uint32_t ACCENT = 0x00DBAAu, WARN = 0xFFB600u, BAD = 0xFF2400u;
constexpr uint32_t ZONE_COL[5] = {0x494955u, 0x49DB55u, 0xB6DB00u, 0xFFB600u, 0xFF2400u};
constexpr uint32_t AXIS_COL[3] = {0xFF4955u, 0x49DB55u, 0x4992FFu};
const char *AXIS_NAME[3] = {"X", "Y", "Z"};
// Pages (ids used by /api/screen.bmp?page=N): 0 overview, 1 spectrum, 2 signal, 3 network, 4 (was the Telegram QR, gone),
// 5 IR tachometer (stick only), 6 sound level meter.
// 7, 8, 9: tests of the vibration meter, the sound level meter and the tachometer with the bot's files.
// 10, 11: boot title and the key hint. 12, 13, 14: bridge (heel and trim, sea state, hull vibration).
// 15: Wi-Fi QR code. 16: the directions of the vibration meter (V / H / A, the shaft).
// 17: Network (Cardputer). 18: the step-by-step measurement (stick); it took the place of 16 in the menu.
constexpr int PAGES = 29, PAGE_GUIDE = 18, PAGE_HELP = 19;
// 20, 21, 22: Magnetometer (stick only): Recording, Live view, Solenoid (shown in the order 21, 22, 20).
constexpr int PAGE_MAG_REC = 20, PAGE_MAG_VIEW = 21, PAGE_MAG_SOL = 22;   // 19: the key hint again, the last page of Settings
// 25..28: graph pages (stick only), after the main page of the Magnetometer, Vibration, Sound level meter and Tachometer.
constexpr int PAGE_G_MAG = 25, PAGE_G_VIB = 26, PAGE_G_SND = 27, PAGE_G_TACHO = 28;
constexpr int PAGE_AXES = 16, PAGE_NET_WIFI = 17;
constexpr int PAGE_TACHO = 5, PAGE_SOUND = 6, PAGE_VTEST = 7, PAGE_STEST = 8, PAGE_TTEST = 9;
constexpr int PAGE_LINK = 3, PAGE_TITLE = 10, PAGE_KEYS = 11, PAGE_BRIDGE = 12, PAGE_SEA = 13, PAGE_HULL = 14, PAGE_WIFI_QR = 15;

// Functions, switched with the side button (Cardputer: arrows left/right); each has its pages,
// switched with the front button (Cardputer: arrows up/down). Link comes last: it is for setting up.
struct Func {
    const char *ru, *en;
    int pages[4];
    int n;
};
const Func FUNCS_ALL[] = {
    {KMTN_FUNC_VIBRO_RU, KMTN_FUNC_VIBRO_EN, {0, board::CARDPUTER ? PAGE_GUIDE : PAGE_G_VIB}, 2},   // stick: only the live vibration, the pump walk is its own function; Cardputer: as before
    {KMTN_FUNC_TACHO_RU, KMTN_FUNC_TACHO_EN, {PAGE_TACHO, PAGE_G_TACHO}, 2},   // stick only
    {KMTN_FUNC_SOUND_RU, KMTN_FUNC_SOUND_EN, {PAGE_SOUND, PAGE_G_SND}, board::CARDPUTER ? 1 : 2},   // the tests (7, 8, 9) are not on the buttons: the browser opens them
    {KMTN_FUNC_TILT_RU, KMTN_FUNC_TILT_EN, {PAGE_BRIDGE, PAGE_SEA, PAGE_HULL}, board::HAS_VIBRO ? 3 : 2},
    {KMTN_FUNC_SET_RU, KMTN_FUNC_SET_EN, {PAGE_LINK, PAGE_WIFI_QR, PAGE_HELP}, 3},
    {"Сеть", "Network", {PAGE_NET_WIFI}, 1},   // Cardputer only
    {KMTN_FUNC_MAG_RU, KMTN_FUNC_MAG_EN, {PAGE_MAG_VIEW, PAGE_G_MAG, PAGE_MAG_SOL, PAGE_MAG_REC}, 4},   // stick only
    {"Замер вибрации", "Vibration test", {PAGE_GUIDE}, 1},   // one screen at a time: what, how (express or full), the point, the countdown, the result
};
constexpr int NFUNCS = 8, FUNC_MAG = 6, FUNC_PUMP = 7;
// The order the side button goes through: the Magnetometer right after the Sound level meter. The numbers above stay
// (the web page and the keys use them); on the Cardputer the Magnetometer is off, so its order is as before.
// Stick: Settings, Pump check, Vibration, Tachometer, Magnetometer, Sound level meter, and round again (the Bridge and Network are off there).
// Cardputer: as it was, Vibration, Tachometer, Sound level meter, Bridge, Settings, Network (Magnetometer and Pump check are off there).
constexpr bool CP = board::CARDPUTER;
constexpr int FUNC_ORDER[NFUNCS] = {CP ? 0 : 4, CP ? 1 : FUNC_PUMP, CP ? 2 : 0, CP ? 3 : 1, CP ? 4 : FUNC_MAG, CP ? 5 : 2, CP ? FUNC_MAG : 3, CP ? FUNC_PUMP : 5};
bool func_on(int f) { return funcs::on_buttons(f, board::CARDPUTER, board::HAS_VIBRO, tacho::AVAILABLE, netscan::AVAILABLE, mag::AVAILABLE); }   // see funcs.h
int order_of(int f) {
    for (int i = 0; i < NFUNCS; ++i)
        if (FUNC_ORDER[i] == f) return i;
    return 0;
}
bool is_test(int p) { return p == PAGE_VTEST || p == PAGE_STEST || p == PAGE_TTEST; }
std::atomic<int> s_test_back{0};   // the page a test was opened from (by the browser)
int func_of(int page) {
    if (page == PAGE_VTEST) return 0;   // the tests belong to their functions, but are not among their pages
    if (page == PAGE_TTEST) return 1;
    if (page == PAGE_STEST) return 2;
    for (int f = 0; f < NFUNCS; ++f)
        for (int i = 0; i < FUNCS_ALL[f].n; ++i)
            if (FUNCS_ALL[f].pages[i] == page) return f;
    return board::HAS_VIBRO ? 0 : 4;   // the boot screens
}
int index_in(int f, int page) {
    for (int i = 0; i < FUNCS_ALL[f].n; ++i)
        if (FUNCS_ALL[f].pages[i] == page) return i;
    return 0;
}

M5Canvas s_c(&M5.Display);
lgfx::PointerWrapper s_w14, s_w18, s_w26, s_w44;
lgfx::VLWfont F14, F18, F26, F44;

std::atomic<int> s_gscale[4];                // graph scale per graph page: 0 now, 1 1 min, 2 3 min, 3 10 min (tachometer: up to 3 min)
bool is_graph(int p) { return p >= PAGE_G_MAG && p <= PAGE_G_TACHO; }
int g_nscales(int g) { return g == 3 ? 3 : 4; }
std::atomic<uint32_t> s_manual_seq{0};      // the measurement the stick started itself (hold of the blue button): kept when it is done
std::atomic<int> s_page{PAGE_TITLE};        // the title, the key hint, then the address to open on the phone
// The magnetometer on the header covers the IR port: while it is there the tachometer shows only a plug (gp_tacho_stub) and measures nothing.
bool tacho_blocked() { return tacho::AVAILABLE && mag::AVAILABLE && func_of(s_page.load()) == 1 && mag::plugged(); }
// No sensor on the wires: the Magnetometer is one plug screen (no pages to turn); the sensor comes, the pages come.
bool mag_stub() { if constexpr (!mag::AVAILABLE) return false; else return func_of(s_page.load()) == FUNC_MAG && magpages::stub(mag::state().found); }
std::atomic<bool> s_boot_link{false};       // that address still shows, nobody has changed the page
int64_t s_boot_us = 0;
std::atomic<uint32_t> s_rev{1};
std::atomic<bool> s_hold{false};              // a power message owns the screen
std::mutex s_mu;
std::mutex s_fb_mu;                         // the canvas, between drawing and a snapshot
std::string s_toast;
int64_t s_toast_until = 0;
// Text entry from the keyboard (Cardputer): owns the screen while set.
bool s_entry = false;
std::string s_entry_title, s_entry_value, s_entry_hint;

// Landscape rotation: M5GFX already turns the Cardputer ADV panel by one step, the stick's not.
uint8_t landscape(bool flip) { return board::CARDPUTER ? (flip ? 2 : 0) : (flip ? 3 : 1); }

void text(const std::string &s, int x, int y, const lgfx::IFont *f, uint32_t color,
          textdatum_t datum = textdatum_t::top_left) {
    s_c.setTextDatum(datum);
    s_c.setTextColor(color);
    s_c.drawString(s.c_str(), x, y, f);
}

std::string fmt(const char *f, double v) {
    char b[32];
    snprintf(b, sizeof(b), f, v);
    return b;
}

// Velocity with sensible digits: 0.42 / 4.52 / 12.3
std::string vfmt(float v) { return fmt(v < 10 ? "%.2f" : v < 100 ? "%.1f" : "%.0f", v); }

// A sensor axis by its direction on the machine (В Г О / V H A) once gravity is seen, else X Y Z.
std::string ax_name(const analysis::Result &r, int a) {
    if (a < 0 || a > 2) return "";
    return r.ori.known ? orient::letter(r.ori.role[a], settings::en()) : AXIS_NAME[a];
}

// Sensor tag: ВСТР internal, ВНЕШ external, 2Д both (external on the
// bearing + internal as the foundation reference). "!" = the external sensor
// was chosen but is not answering, so the internal one measures.
// Stick screen language: Russian, or English for everyone else (set by the page).
const char *L(const char *ru, const char *en) { return settings::en() ? en : ru; }

// Sensor names and errors come from the drivers in Russian (the page translates
// them itself); the screen needs them in English too.
std::string msg(const std::string &ru) {
    if (!settings::en()) return ru;
    static const char *const MAP[][2] = {
        {"LIS3DSH не найден: проверьте провода", "LIS3DSH not found: check wires"},
        {"LIS3DSH не найден", "LIS3DSH not found"},
        {"LIS3DSH: SPI не запустился", "LIS3DSH: SPI failed"},
        {"LIS3DSH: чужой ID", "LIS3DSH: wrong ID"},
        {"LIS3DSH: ошибка настройки", "LIS3DSH: setup error"},
        {"LIS3DSH (внешний)", "LIS3DSH (external)"},
        {"BMI270 не отвечает", "BMI270 not answering"},
        {"BMI270: ошибка настройки", "BMI270: setup error"},
        {"BMI270 (встроенный)", "BMI270 (built-in)"},
        {"датчик не отвечает", "sensor is silent"},
        {"перезапуск датчика", "restarting sensor"},
        {"безопасный режим", "safe mode"},
        {"нет памяти", "no memory"},
        {"не выбран", "not selected"},
        {"запуск…", "starting…"},
    };
    for (auto &m : MAP)
        if (ru == m[0]) return m[1];
    return ru;
}

[[maybe_unused]] void sensor_tag(int x, int y) {
    uint8_t mode = settings::get().sensor;
    bool ext_ok = acq::main_ch() == acq::CH_EXT;
    const char *t = mode == SENSOR_BMI270 ? L("ВСТР", "INT") : !ext_ok ? L("ВСТР!", "INT!") : mode == SENSOR_BOTH ? (acq::dual() ? L("2Д", "2S") : L("ВНЕШ", "EXT")) : L("ВНЕШ", "EXT");
    text(t, x, y, &F14, mode != SENSOR_BMI270 && !ext_ok ? WARN : DIM);
}

// Wi-Fi mark: three bars. Accent: a phone has the page open; white: on a Wi-Fi network; grey: own network only.
int wifi_mark(int right) {
    uint32_t c = web::clients() > 0 ? ACCENT : net::connected() ? TEXT : DIM;
    int x = right - 13;
    for (int i = 0; i < 3; ++i) s_c.fillRect(x + i * 5, 13 - (i + 1) * 3 - 1, 3, (i + 1) * 3 + 1, c);
    return x;
}

// Top line: the function's name, dots for its pages, a pause or recording mark, Wi-Fi and the charge.
void status_bar(const char *) {
    int page = s_page;
    int f = func_of(page);
    const Func &fn = FUNCS_ALL[f];
    const char *title = settings::en() ? fn.en : fn.ru;
    text(title, 4, 2, &F14, TEXT);
    int x = 4 + (int)s_c.textWidth(title, &F14) + 8;
    const int npages = magpages::count(!mag_stub(), fn.n);   // the Magnetometer's plug has one page: no dots
    if (npages > 1) {
        int cur = index_in(f, page);
        for (int i = 0; i < npages; ++i) {
            if (i == cur) s_c.fillCircle(x + 3, 10, 3, ACCENT);
            else s_c.drawCircle(x + 3, 10, 3, DIM);
            x += 10;
        }
        x += 4;
    }
    power::State ps = power::state();
    // Battery: an outline with the charge number inside (no % sign), a fill behind it by the charge.
    int bx = 236;
    if (ps.pct >= 0) {
        uint32_t bc = ps.low ? BAD : ps.charging ? ACCENT : MUTED;
        const int bw = 32, bh = 17, by = 1;
        bx = 236 - 3 - bw;
        s_c.drawRoundRect(bx, by, bw, bh, 3, bc);
        s_c.fillRect(bx + bw, by + 4, 3, bh - 8, bc);
        int fw = (bw - 4) * std::clamp(ps.pct, 0, 100) / 100;
        if (fw > 0) s_c.fillRect(bx + 2, by + 2, fw, bh - 4, ps.low ? 0x5A1010u : ps.charging ? 0x0B4A3Au : 0x2A3340u);
        std::string n = std::to_string(std::clamp(ps.pct, 0, 100));
        text(n, bx + bw / 2, by + bh / 2, &F14, ps.low ? BAD : TEXT, textdatum_t::middle_center);
    }
    int right = wifi_mark(bx - 6) - 6;
    std::string mark = sdcard::recording() ? std::string(L("ЗАПИСЬ ", "REC ")) + std::to_string(sdcard::rec_seconds()) + L(" с", " s")
                       : analysis::frozen() && (f == 0 || s_page == PAGE_HULL) ? L("СТОП-КАДР", "FROZEN") : "";
    if (!mark.empty()) {
        text(mark, right, 2, &F14, sdcard::recording() ? BAD : WARN, textdatum_t::top_right);
        right -= (int)s_c.textWidth(mark.c_str(), &F14) + 6;
    }
    // Sensor: shown on the vibration pages only when it is not the built-in one, or the external one is missing.
    if (f == 0 && settings::get().sensor != SENSOR_BMI270) {
        bool ext_ok = acq::main_ch() == acq::CH_EXT;
        const char *t = !ext_ok ? L("ВСТР!", "INT!") : settings::get().sensor == SENSOR_BOTH && acq::dual() ? L("2Д", "2S") : L("ВНЕШ", "EXT");
        if (x + (int)s_c.textWidth(t, &F14) < right) text(t, x, 2, &F14, ext_ok ? DIM : WARN);
    }
}

// Draws `s` word-wrapped into `w` pixels from (x, y); returns the y below the last line.
int wrap(const std::string &s, int x, int y, int w, const lgfx::IFont *f, uint32_t color, int lh) {
    std::string line, word;
    auto flush = [&]() { if (!line.empty()) { text(line, x, y, f, color); y += lh; line.clear(); } };
    for (size_t i = 0; i <= s.size(); ++i) {
        char c = i < s.size() ? s[i] : ' ';
        if (c != ' ' && c != '\n') { word += c; continue; }
        if (!word.empty()) {
            std::string t = line.empty() ? word : line + " " + word;
            if (!line.empty() && s_c.textWidth(t.c_str(), f) > w) { flush(); line = word; }
            else line = t;
            word.clear();
        }
        if (c == '\n') flush();
    }
    flush();
    return y;
}

// Joins pieces with two spaces while they fit in `w` pixels.
std::string fit(const std::vector<std::string> &parts, int w, const lgfx::IFont *f) {
    std::string out;
    for (auto &p : parts) {
        if (p.empty()) continue;
        std::string t = out.empty() ? p : out + "  " + p;
        if (s_c.textWidth(t.c_str(), f) > w) break;
        out = t;
    }
    return out;
}

// A text cut to `w` pixels with an ellipsis at the end (not in the middle of a UTF-8 letter).
std::string ellipsize(std::string t, int w, const lgfx::IFont *f) {
    if (s_c.textWidth(t.c_str(), f) <= w) return t;
    while (t.size() > 1) {
        t.pop_back();
        while (t.size() > 1 && (uint8_t(t.back()) & 0xC0) == 0x80) t.pop_back();
        if (t.size() > 1 && uint8_t(t.back()) >= 0xC0) t.pop_back();
        if (s_c.textWidth((t + "…").c_str(), f) <= w) break;
    }
    return t + "…";
}

// What the overview shows, steadied: the analysis gives a new result about once
// a second, and at rest every figure dances in its last digit.
struct Steady {
    uint32_t seq = 0;
    float v = -1, shown = -1, kurt = -1;
    int axis = -1;
    bool rest = false;
    int rest_votes = 0;
} s_steady;

void steady_update(const analysis::Result &r) {
    Steady &d = s_steady;
    if (r.seq == d.seq) return;
    bool restart = r.seq < d.seq || r.seq > d.seq + 5;   // sensor restarted, or a long pause
    d.seq = r.seq;
    float v = r.v_rms;
    // Filter (~2 results); a big change (the pump starts or stops) goes through at once.
    if (d.v < 0 || restart || std::fabs(v - d.v) > std::max(0.1f, 0.3f * d.v)) d.v = v;
    else d.v += 0.45f * (v - d.v);
    // Change the digits only when the filtered value has really moved.
    float step = d.v < 10 ? 0.01f : d.v < 100 ? 0.1f : 1.0f;
    if (d.shown < 0 || restart || std::fabs(d.v - d.shown) >= 1.5f * step + 0.03f * d.shown) d.shown = d.v;
    // Axis: another one has to be clearly stronger to take over.
    int w = r.worst;
    if (d.axis < 0 || restart || r.axis[w].v_rms_mms > 1.15f * r.axis[d.axis].v_rms_mms) d.axis = w;
    // Kurtosis of a short block jumps with every knock on the table: smoothed.
    float ku = r.axis[d.axis].kurtosis;
    d.kurt = d.kurt < 0 || restart ? ku : d.kurt + 0.3f * (ku - d.kurt);
    // At rest: no line stands out, no speed, and the level is a small part of
    // zone A (the sensor's own noise: 0.05-0.1 mm/s built-in, more external).
    // Three results in a row either way; a level above the limit ends it at once.
    float lim = 0.25f * (r.iso_ab > 0 ? r.iso_ab : settings::get().zone_ab);
    bool quiet = r.mo.peak_hz <= 0 && r.mo.rpm_hz <= 0 && d.shown < lim;
    d.rest_votes = quiet ? std::min(3, std::max(0, d.rest_votes) + 1) : std::max(-3, std::min(0, d.rest_votes) - 1);
    if (restart) d.rest = false;
    if (d.rest_votes >= 3) d.rest = true;
    if (d.rest_votes <= -3 || d.shown >= lim) d.rest = false;
}

void page_overview(const acq::Status &st, const analysis::Result &r) {
    status_bar(L("Обзор", "Overview"));
    if (!st.running) {
        text(L("Датчик", "Sensor"), 120, 40, &F18, MUTED, textdatum_t::top_center);
        text(st.error.empty() ? L("запуск…", "starting…") : msg(st.error), 120, 66, &F18, WARN, textdatum_t::top_center);
        return;
    }
    if (!r.seq) {
        text(L("Набираю данные…", "Collecting data…"), 120, 56, &F18, MUTED, textdatum_t::top_center);
        return;
    }
    steady_update(r);
    const Steady &d = s_steady;
    const auto &mo = r.mo;
    bool rest = d.rest;
    // Zone badge
    uint32_t zc = ZONE_COL[r.zone];
    s_c.fillRoundRect(4, 22, 44, 50, 8, zc);
    text(analysis::zone_name(r.zone), 26, 32, &F26, BG, textdatum_t::top_center);
    // Headline velocity
    text(vfmt(d.shown), 56, 20, &F44, rest ? MUTED : TEXT);
    text(L("мм/с RMS", "mm/s RMS"), 236, 26, &F14, MUTED, textdatum_t::top_right);
    if (!rest) text(std::string(L("ось ", "axis ")) + ax_name(r, d.axis), 236, 44, &F14, AXIS_COL[d.axis], textdatum_t::top_right);
    for (int a = 0; a < 3; ++a) {
        float frac = std::min(1.0f, r.axis[a].v_rms_mms / std::max(0.1f, (r.iso_cd > 0 ? r.iso_cd : settings::get().zone_cd) * 1.5f));
        s_c.fillRect(4 + a * 15, 75, 13, 3, DIM);
        s_c.fillRect(4 + a * 15, 75, std::max(1, int(13 * frac)), 3, AXIS_COL[a]);
    }
    // Running speed: big, with where it comes from.
    int x = 4;
    if (rest) {
        text(L("покой", "at rest"), x, 80, &F26, MUTED);
        x += s_c.textWidth(L("покой", "at rest"), &F26) + 8;
        text(L("вибрации нет", "no vibration"), x, 90, &F14, DIM);
    } else if (mo.rpm_hz > 0) {
        std::string rpm = fmt("%.0f", mo.rpm_hz * 60);
        text(rpm, x, 80, &F26, TEXT);
        x += s_c.textWidth(rpm.c_str(), &F26) + 5;
    } else {
        text("—", x, 80, &F26, DIM);
        x += s_c.textWidth("—", &F26) + 5;
    }
    if (!rest) {
        text(L("об/мин", "rpm"), x, 90, &F14, MUTED);
        x += s_c.textWidth(L("об/мин", "rpm"), &F14) + 6;
        bool sure = mo.rpm_src == machine::RPM_MANUAL || (mo.rpm_src == machine::RPM_AUTO && mo.rpm_conf >= 0.4f);
        const char *src = mo.rpm_src == machine::RPM_MANUAL ? L("ручн.", "manual") : sure ? L("авто", "auto") : "?";
        text(src, x, 90, &F14, sure ? ACCENT : WARN);
    }
    // Right of the speed: background / coherence state.
    if (r.bg_sub) text(L("фон вычтен", "bg removed"), 236, 90, &F14, ACCENT, textdatum_t::top_right);
    else if (r.dual) text(L("подавл. 2Д", "2S cleaned"), 236, 90, &F14, ACCENT, textdatum_t::top_right);
    else if (mo.mains_hz > 0) text(fmt(L("сеть %.0f", "mains %.0f"), mo.mains_hz), 236, 90, &F14, DIM, textdatum_t::top_right);
    // Bottom line: what matters most, as much as fits.
    const auto &m = r.axis[d.axis];
    uint8_t mode = settings::get().sensor;
    if (mode != SENSOR_BMI270 && r.main_ch != acq::CH_EXT) {
        text(L("внешний датчик не найден", "external sensor not found"), 4, 114, &F14, WARN);
        return;
    }
    if (r.overload) {
        text(L("Перегрузка датчика: занижено", "Sensor overload: reads low"), 4, 114, &F14, WARN);
        return;
    }
    std::vector<std::string> parts;
    if (std::fabs(mo.v_pump[d.axis] - m.v_rms_mms) > 0.01f) parts.push_back(L("насос ", "pump ") + vfmt(mo.v_pump[d.axis]));
    if (mo.peak_hz > 0) parts.push_back(L("пик ", "peak ") + fmt(L("%.1f Гц", "%.1f Hz"), mo.peak_hz));
    parts.push_back(L("эксц ", "kurt ") + fmt("%.1f", d.kurt));
    parts.push_back(L("ВЧ ", "HF ") + fmt("%.3f g", m.hf_rms_g));
    // At rest the kurtosis is the sensor's noise and the knocks on the table: no warning.
    text(fit(parts, 232, &F14), 4, 114, &F14, rest ? DIM : d.kurt > 5 ? WARN : MUTED);
}

void page_spectrum(const analysis::Result &r) {
    status_bar(L("Спектр", "Spectrum"));
    if (!r.seq || r.spectrum[0].empty()) {
        text(L("Нет данных", "No data"), 120, 56, &F18, MUTED, textdatum_t::top_center);
        return;
    }
    const auto &sp = r.spectrum[r.worst];
    const int x0 = 4, y0 = 22, w = 232, h = 92;
    float fmax = r.f_hi;
    // Velocity per pixel column: max of the lines falling into it.
    std::vector<float> col(w, 0.0f);
    for (size_t k = 1; k < sp.size(); ++k) {
        float f = k * r.df;
        if (f < r.f_lo || f > fmax) continue;
        int x = int(f / fmax * (w - 1));
        float v = sp[k] * 9806.65f / (2 * 3.14159265f * f);
        col[x] = std::max(col[x], v);
    }
    float top = std::max(0.05f, *std::max_element(col.begin(), col.end()) * 1.1f);
    s_c.drawFastHLine(x0, y0 + h, w, DIM);
    for (int x = 0; x < w; ++x) {
        int bh = int(col[x] / top * h);
        if (bh > 0) s_c.drawFastVLine(x0 + x, y0 + h - bh, bh, AXIS_COL[r.worst]);
    }
    for (int f = 100; f < fmax; f += 100) {
        int x = x0 + int(f / fmax * (w - 1));
        s_c.drawFastVLine(x, y0 + h, 3, MUTED);
    }
    // Lines of other machines: grey ticks under the axis.
    for (auto &l : r.mo.lines) {
        if (l.kind != machine::LINE_FOREIGN || l.hz > fmax) continue;
        s_c.drawFastVLine(x0 + int(l.hz / fmax * (w - 1)), y0 + h + 1, 2, DIM);
    }
    if (r.mo.peak_hz > 0)
        text(fmt(L("%.1f Гц", "%.1f Hz"), r.mo.peak_hz) + "  " + vfmt(r.mo.peak_v) + L(" мм/с", " mm/s"), 236, 22, &F14, TEXT, textdatum_t::top_right);
    text("0", x0, 118, &F14, MUTED);
    text(fmt(L("%.0f Гц", "%.0f Hz"), fmax), 236, 118, &F14, MUTED, textdatum_t::top_right);
    text(std::string(L("ось ", "axis ")) + ax_name(r, r.worst), 120, 118, &F14, AXIS_COL[r.worst], textdatum_t::top_center);
}

// The three lanes of the waveform; y0 the top, lane the height of one. Returns the span (g).
float wave_lanes(const analysis::Result &r, int x0, int w, int y0, int lane) {
    const int n = w;                               // one sample per pixel
    static float buf[232 * 3];
    int ch = acq::main_ch();
    uint64_t head = acq::head(ch);
    if (head < uint64_t(n) || !acq::copy(ch, head - n, n, buf, acq::session(ch))) return 0;
    float mean[3] = {}, span = 0.02f;
    for (int a = 0; a < 3; ++a) {
        for (int i = 0; i < n; ++i) mean[a] += buf[i * 3 + a];
        mean[a] /= n;
        for (int i = 0; i < n; ++i) span = std::max(span, std::fabs(buf[i * 3 + a] - mean[a]));
    }
    for (int a = 0; a < 3; ++a) {
        int cy = y0 + lane * a + lane / 2;
        s_c.drawFastHLine(x0, cy, w, SURF);
        int prev = cy;
        for (int i = 0; i < n; ++i) {
            int y = cy - int((buf[i * 3 + a] - mean[a]) / span * (lane / 2 - 1));
            if (i) s_c.drawLine(x0 + i - 1, prev, x0 + i, y, AXIS_COL[a]);
            prev = y;
        }
    }
    return span;
}

// Directions: the device seen from the front with its axes, each named by its direction on the
// machine (В Г О); the one taken as the shaft is bright. A long press (Enter) turns the shaft to the next axis.
void page_axes(const acq::Status &st, const analysis::Result &r) {
    status_bar(L("Оси", "Axes"));
    if (!st.running || !r.seq || !r.ori.known) {
        wrap(L("Поставьте прибор на насос и не трогайте: оси определятся по гравитации.",
               "Put the device on the pump and let go: the axes come from gravity."), 4, 30, 232, &F18, MUTED, 22);
        return;
    }
    const orient::Axes &o = r.ori;
    // The device (screen to you): X across the screen, Y up the screen, Z out of it.
    const int cx = 58, cy = 76;
    s_c.drawRoundRect(cx - 34, cy - 21, 68, 42, 6, DIM);
    auto col = [&](int a) { return a == o.shaft ? ACCENT : a == o.up ? TEXT : MUTED; };
    auto arrow = [&](int x0, int y0, int x1, int y1, uint32_t c, float w) {
        s_c.drawWideLine(x0, y0, x1, y1, w, c);
        float dx = float(x1 - x0), dy = float(y1 - y0), len = std::sqrt(dx * dx + dy * dy);
        dx /= len, dy /= len;
        for (int e = 0; e < 2; ++e) {   // heads at both ends: the sign does not matter for RMS
            float ex = e ? x1 : x0, ey = e ? y1 : y0, sx = e ? dx : -dx, sy = e ? dy : -dy;
            s_c.fillTriangle(int(ex + 2 * sx), int(ey + 2 * sy), int(ex - 6 * sx - 4 * sy), int(ey - 6 * sy + 4 * sx),
                             int(ex - 6 * sx + 4 * sy), int(ey - 6 * sy - 4 * sx), c);
        }
    };
    const bool en = settings::en();
    arrow(cx - 50, cy, cx + 50, cy, col(0), o.shaft == 0 ? 1.6f : 0.8f);
    arrow(cx, cy - 46, cx, cy + 46, col(1), o.shaft == 1 ? 1.6f : 0.8f);
    text(orient::letter(o.role[0], en), cx + 56, cy - 9, &F18, col(0));
    text(orient::letter(o.role[1], en), cx + 7, cy - 52, &F18, col(1));
    const int zx = cx - 22, zy = cy - 11;   // Z: out of the screen
    s_c.drawCircle(zx, zy, 6, col(2));
    if (o.shaft == 2) s_c.drawCircle(zx, zy, 7, col(2));
    s_c.fillCircle(zx, zy, 2, col(2));
    text(orient::letter(o.role[2], en), zx - 9, zy - 9, &F18, col(2), textdatum_t::top_right);
    // What it means, on the right.
    const int x = 124, w = 112;
    const char *along = o.shaft == 0 ? L("вдоль прибора", "along the device")
                      : o.shaft == 1 ? L("поперёк прибора", "across the device") : L("сквозь экран", "through the screen");
    int y = wrap(std::string(L("Вал: ", "Shaft: ")) + along, x, 24, w, &F14, ACCENT, 16);
    y = wrap(o.vertical ? L("насос вертикальный", "vertical pump") : L("насос горизонтальный", "horizontal pump"), x, y + 2, w, &F14, TEXT, 16);
    if (acq::main_ch() == acq::CH_EXT) y = wrap(L("оси внешнего датчика", "external sensor axes"), x, y + 2, w, &F14, MUTED, 16);
    if (o.tilt > 30) y = wrap(std::string(L("наклон ", "tilt ")) + fmt("%.0f°", o.tilt) + L(": оси приблизительно", ": axes approximate"), x, y + 2, w, &F14, WARN, 16);
    else y = wrap(std::string(L("наклон ", "tilt ")) + fmt("%.0f°", o.tilt), x, y + 2, w, &F14, MUTED, 16);
    text(board::KEYBOARD ? L("Enter: сменить вал", "Enter: change shaft") : L("Держите кнопку: вал", "Hold button: shaft"),
         236, 118, &F14, MUTED, textdatum_t::top_right);
}

// ---------- Step-by-step measurement (guide.cpp) ----------
// The machine side on (or standing), the point to measure in red, the stick on it with its long side along the shaft.
// u runs along the shaft (0 the motor's rear .. 120 the pump's rear), v across it; a vertical machine is turned on its end.
void guide_pic(const guide::State &g, int point, int ox, int oy) {
    const bool vert = g.vertical && g.kind != guide::UNIT;
    constexpr float VS = 0.5f;   // a standing pump: shorter (it must end above the foot, y 101) and lower (the A/B caption stands over it)
    if (vert) oy += 17; else oy += 2;
    constexpr float PK = 0.9f;   // a lying pump is a little narrower: it ends at x 106 like the unit, the texts keep their distance from it
    auto rect = [&](float u, float v, float w, float h, uint32_t c, bool fill) {
        int x = vert ? ox + 58 + int(v * .8f) : ox + int(u * PK), y = vert ? oy + int(u * VS) : oy + 46 + int(v);
        int ww = vert ? int(h * .8f) : int(w * PK), hh = vert ? int(w * VS) : int(h);
        if (fill) s_c.fillRect(x, y, ww, hh, c);
        else s_c.drawRect(x, y, ww, hh, c);
    };
    auto at = [&](float u, float v, int &x, int &y) {
        x = vert ? ox + 58 + int(v * .8f) : ox + int(u * PK);
        y = vert ? oy + int(u * VS) : oy + 46 + int(v);
    };
    constexpr uint32_t METAL = 0x9292AAu, DARK = 0x494955u, BASE = 0x242455u;
    int pu = 0;
    if (g.kind == guide::PUMP) {
        if (!vert) rect(4, 24, 112, 7, BASE, true);
        else s_c.fillRect(ox + 28, oy + int(118 * VS), 62, 5, BASE);
        rect(2, -15, 8, 30, DARK, true);                                  // fan cover
        rect(10, -19, 42, 38, METAL, true);                               // motor with its fins
        for (int i = 0; i < 4; ++i) rect(13, -14 + i * 8, 36, 2, DARK, true);
        rect(10, -20, 4, 40, TEXT, true), rect(48, -20, 4, 40, TEXT, true);   // end shields
        rect(52, -3, 18, 6, TEXT, true);                                  // shaft
        rect(56, -8, 8, 16, DARK, true);                                  // coupling
        rect(68, -11, 12, 22, METAL, true);                               // the pump's bearing at the coupling
        int x, y;
        at(93, 2, x, y);
        s_c.fillCircle(x, y, vert ? 12 : int(19 * PK), METAL);                                  // volute
        s_c.fillCircle(x, y, vert ? 7 : int(11 * PK), DARK);
        if (!vert) rect(98, -30, 12, 16, METAL, true);                    // discharge
        else s_c.fillRect(ox + 72, oy + int(85 * VS), 22, 10, METAL);
        rect(109, -9, 9, 18, METAL, true);                                // the bearing at the far end
        static const int U[4] = {50, 12, 74, 113};
        static const int TOPS[4] = {-20, -20, -11, -9};
        pu = vert && point == 1 ? 26 : U[point & 3];
        int v = TOPS[point & 3];
        at(pu, v, x, y);
        int dx = vert ? -5 : 0, dy = vert ? 0 : -5;
        // the stick: its long side along the shaft
        if (vert) s_c.fillRoundRect(x + dx * 2 - 3, y - 12, 10, 24, 3, ACCENT);
        else s_c.fillRoundRect(x - 12, y + dy * 2 - 1, 24, 10, 3, ACCENT);
        s_c.fillCircle(x + (vert ? -8 : 0), y + (vert ? 0 : -6), 4, BAD);
        return;
    }
    s_c.fillRect(ox + 6, oy + 78, 108, 6, BASE);                          // unit: a casing with grilles
    s_c.fillRoundRect(ox + 14, oy + 18, 92, 60, 6, METAL);
    for (int i = 0; i < 5; ++i) s_c.fillRect(ox + 24, oy + 44 + i * 6, 34, 2, DARK);
    s_c.fillCircle(ox + 84, oy + 54, 14, DARK);
    s_c.fillRoundRect(ox + 52, oy + 26, 22, 42, 3, ACCENT);               // the stick upright on its side, the screen to us
    s_c.fillRoundRect(ox + 55, oy + 29, 16, 26, 2, BG);
    s_c.fillRect(ox + 59, oy + 67, 8, 5, BAD);                            // the USB port down
}

// The name of a point: "Мотор" / "Насос" and where on it: "у муфты" / "с торца" (the stick's phone screens say it the same way).
std::string guide_name(const guide::State &g, int i) {
    if (g.kind == guide::UNIT) return g.express || guide::points(g) < 2 ? std::string(L("Юнит", "Unit")) : std::string(L("Точка ", "Point ")) + std::to_string(i + 1);   // a full walk: the points the page chose, one by default
    return (i & 3) < 2 ? L("Мотор", "Motor") : L("Насос", "Pump");
}
const char *guide_where(int i) { return (i & 1) ? L("с торца", "far end") : L("у муфты", "at coupling"); }
std::string guide_point(const guide::State &g, int i) {
    return g.kind == guide::UNIT ? guide_name(g, i) : guide_name(g, i) + ", " + guide_where(i);
}

// Where on the machine, in the picture's corner (on the motor and on the pump alike).
void guide_ab(const guide::State &g, int point) {
    if (g.kind != guide::PUMP) return;
    text(guide_where(point), 4, 18, &F14, (point & 1) ? WARN : ACCENT);
}

const char *guide_opt(guide::Opt o, bool express = false) {
    using namespace guide;
    switch (o) {
    case O_HORIZ: return L("Горизонтальный", "Horizontal pump");
    case O_VERT: return L("Вертикальный", "Vertical pump");
    case O_UNIT: return L("Юнит", "Unit");
    case O_BACK: return L("Назад", "Back");
    case O_GO: return L("Мерить", "Measure");
    case O_SKIP: return express ? L("Ещё точка", "Other point") : L("Пропустить", "Skip");
    case O_FINISH: return L("Итог", "Summary");
    case O_NEXT: return L("Дальше", "Next");
    case O_AGAIN: return L("Ещё раз", "Again");
    case O_NEW: return express ? L("Заново", "Restart") : L("Новый замер", "New one");
    default: return "";
    }
}

// In words: can it run on.
const char *guide_verdict(const guide::Point &p, bool express = false) {
    if (p.over && p.zone != 4) return L("Перегрузка: занижено", "Overload: too low");
    int zone = p.zone;
    switch (zone) {
    case 1: case 2: return L("Можно работать", "Fit to run");
    case 3: return L("Следить, готовить ремонт", "Watch, plan a repair");
    case 4: return L("Нужен ремонт", "Needs repair");
    default: return express ? L("Норма не задана", "Norm not set") : L("Задайте кВт на телефоне", "Set the kW on the phone");
    }
}

// The choices: the one under the cursor is lit; a gap between the rows. What the buttons do is said once, at the bottom (guide_foot).
void guide_opts(const guide::State &g, int x, int y, int w, const lgfx::IFont *f = &F18, int step = 21, int gap = 3) {
    guide::Opt o[3];
    int n = guide::options(g, o);
    for (int i = 0; i < n; ++i) {
        const bool on = i == g.sel;
        const int h = step - 1;
        if (on) s_c.fillRoundRect(x, y, w, h, 4, ACCENT);
        text(guide_opt(o[i], g.express), x + 6, y + (step - 1) / 2, f, on ? BG : MUTED, textdatum_t::middle_left);
        y += h + gap;
    }
}

// The two buttons of the stick: the top (side) one leaves the screen, the blue (big) one moves along the choices (a short press) and takes the one under the cursor (a long press).
// Two lines, one font and one colour on every choice screen (221 px at most, the screen is 240).
void guide_foot() {
    text(L("синяя: дальше, держать: выбор", "blue: next, hold: select"), 120, 101, &F14, MUTED, textdatum_t::top_center);
    text(L("верхняя: выход", "top: exit"), 120, 117, &F14, MUTED, textdatum_t::top_center);
}

void gp_batt(int right, int y);

const char *gt(gtext::Id id);

// On a unit the stick hangs upright, the USB port down: these screens are drawn upright too.
void page_guide_tall(const guide::State &g) {
    using namespace guide;
    s_c.setRotation((4 - landscape(settings::get().flip)) & 3);
    const int W = 135, cx = W / 2;
    auto mid = [&](const char *s, int y, const lgfx::IFont *f, uint32_t c) { text(s, cx, y, f, c, textdatum_t::top_center); };
    // A unit's stick hangs upright, so these two are portrait; the look is that of the landscape ones: a black screen, the heading in
    // 18 px white, the hints in 14 px grey, warnings in amber, the figure in the accent colour, the buttons in the foot in grey.
    auto foot = [&]() {   // "blue: cancel, top: exit" does not fit one line in 135 px: two lines, as on the other upright screens
        mid(L("синяя: отмена,", "blue: cancel,"), 205, &F14, MUTED);
        mid(L("верхняя: выход", "top: exit"), 220, &F14, MUTED);
    };
    if (g.step == MEASURE) {
        mid(gt(gtext::MEASURING), 6, &F18, TEXT);
        {   // one line if it fits 135 px, else two (split at the last space that leaves the first part inside)
            std::string t = gt(gtext::STILL), rest;
            for (size_t k = t.size(); s_c.textWidth(t.c_str(), &F14) > W - 2 && k > 0; --k)
                if (t[k - 1] == ' ' && s_c.textWidth(t.substr(0, k - 1).c_str(), &F14) <= W - 2) { rest = t.substr(k); t = t.substr(0, k - 1); break; }
            mid(t.c_str(), 30, &F14, MUTED);
            if (!rest.empty()) mid(rest.c_str(), 44, &F14, MUTED);
        }
        s_c.drawRect(8, 110, W - 16, 9, MUTED);
        s_c.fillRect(8, 110, std::max(2, int((W - 16) * g.progress)), 9, ACCENT);
        foot();
    } else if (g.step == COUNT) {
        mid(gt(gtext::HANDS), 6, &F18, TEXT);
        if (!g.express) mid(guide_point(g, g.point).c_str(), 30, &F14, ACCENT);   // under the heading, which of the two readings
        mid(std::to_string(g.left).c_str(), 60, &F44, ACCENT);
        if (g.hint != H_NONE) {   // the amber lines (18 px, 14 px where 18 does not fit 135)
            const char *l1 = g.hint == H_UPRIGHT ? gt(gtext::UNIT_1) : g.hint == H_MOVED ? gt(gtext::MOVED) : gt(gtext::NOSENS);
            const char *l2 = g.hint == H_UPRIGHT ? gt(gtext::UNIT_2) : g.hint == H_MOVED ? gt(gtext::MOVED_2) : gt(gtext::NOSENS_2);
            const bool big = std::max(s_c.textWidth(l1, &F18), s_c.textWidth(l2, &F18)) <= W - 2;
            mid(l1, 130, big ? &F18 : &F14, WARN);
            mid(l2, big ? 154 : 150, big ? &F18 : &F14, WARN);
        }
        foot();
    } else {
        const Point &p = g.pts[0];
        uint32_t c = p.zone ? ZONE_COL[p.zone] : TEXT;
        mid(L("Юнит", "Unit"), 6, &F18, TEXT);
        int y = 34;
        if (p.zone) {
            s_c.fillRoundRect(cx - 18, y, 36, 36, 5, c);
            text(analysis::zone_name(analysis::Zone(p.zone)), cx, y + 19, &F26, BG, textdatum_t::middle_center);
            y += 42;
        }
        mid((vfmt(p.v) + L(" мм/с", " mm/s")).c_str(), y, &F18, TEXT);
        mid(p.zone == 0 && p.over ? L("Перегрузка", "Overload") : p.zone == 0 ? (g.express ? L("норма не", "norm not") : L("задайте кВт", "set the kW")) : p.zone < 3 ? L("Можно работать", "Fit to run") : p.zone == 3 ? L("Следить", "Watch it") : L("Нужен ремонт", "Needs repair"), y + 28, &F14, c);
        mid(p.zone == 0 && p.over ? L("занижено", "too low") : p.zone == 0 ? (g.express ? L("задана", "set") : L("на телефоне", "on the phone")) : L("ориентир", "a rough guide"), y + 45, &F14, MUTED);
        if (g.step == SUMMARY) mid(L("держать: новый", "hold: a new one"), 216, &F14, MUTED);
        else {
            guide_opts(g, 14, 140, W - 28, &F14, 17, 2);
            mid(L("синяя: дальше,", "blue: next,"), 190, &F14, MUTED);   // the same two lines as the landscape foot; the first is wrapped: 135 px are not enough
            mid(L("держать: выбор", "hold: select"), 205, &F14, MUTED);
            mid(L("верхняя: выход", "top: exit"), 220, &F14, MUTED);
        }
    }
    if (!board::CARDPUTER) gp_batt(W - 2, 4);
    s_c.setRotation(0);
}

// ---------- The stick's measurement screens: one grid (main/guide_art.h), texts in main/guide_text.h ----------
// No status bar (no Wi-Fi, no battery): a low battery shows as a red battery in the corner of the heading line.
const char *gt(gtext::Id id) {
    static const char *const RU[] = {
#define X(id, size, ru, en) ru,
        GUIDE_TEXTS(X)
#undef X
    };
    static const char *const EN[] = {
#define X(id, size, ru, en) en,
        GUIDE_TEXTS(X)
#undef X
    };
    return (settings::en() ? EN : RU)[id];
}
#define GT(id) gt(gtext::id)


void gp_batt(int right, int y) {
    if (!power::state().low) return;
    const int w = 20, h = 10;
    const int x = right - 2 - w;
    s_c.drawRoundRect(x, y, w, h, 2, BAD);
    s_c.fillRect(x + w, y + 3, 2, h - 6, BAD);
    s_c.fillRect(x + 2, y + 2, 3, h - 4, BAD);
}

// A velocity on these screens: one decimal (none from 100 up), a comma in Russian.
std::string gp_num(float v) {
    std::string r = fmt(v < 100 ? "%.1f" : "%.0f", v);
    if (!settings::en())
        for (char &c : r)
            if (c == '.') c = ',';
    return r;
}

void gp_title(const char *t) { text(t, gart::RX, gart::TITLE_Y, &F18, TEXT); }
void gp_foot(gtext::Id id) { text(gt(id), 120, gart::FOOT_Y, &F14, MUTED, textdatum_t::top_center); }

// The plate with the machine on it. dot: the point (0..3) of the red dot, -1 none; stick: 1 a unit's stick upright (USB down), 2 on its side.
void gp_plate(bool tall, uint32_t col = SURF) {
    s_c.fillRoundRect(gart::PX0, gart::PY0, gart::PX1 - gart::PX0, (tall ? gart::PY1_TALL : gart::PY1_CAP) - gart::PY0, 6, col);
}
void gp_art(gart::Art a, bool tall, int dot, int stick = 0) {
    gp_plate(tall);
    const gart::ArtDef &d = gart::ARTS[a];
    const float k = tall ? d.k_tall : d.k_cap;
    const float cx = (gart::PX0 + gart::PX1) / 2.0f, cy = (gart::PY0 + (tall ? gart::PY1_TALL : gart::PY1_CAP)) / 2.0f + (tall ? 1 : 0);
    auto X = [&](float u) { return int(lroundf(cx + u * k)); };
    auto Y = [&](float v) { return int(lroundf(cy + v * k)); };
    for (int i = 0; i < d.n; ++i) {
        const gart::Prim &p = d.p[i];
        if (p.op == 'C') {
            const int r = int(lroundf(p.c * k));
            s_c.fillCircle(X(p.a), Y(p.b), r, MUTED);
            s_c.fillCircle(X(p.a), Y(p.b), r - 2, SURF);
        } else if (p.op == 'R') {
            const int x0 = X(p.a), y0 = Y(p.b), x1 = X(p.c), y1 = Y(p.d);
            s_c.fillRect(x0, y0, x1 - x0 + 1, 2, MUTED);
            s_c.fillRect(x0, y1 - 1, x1 - x0 + 1, 2, MUTED);
            s_c.fillRect(x0, y0, 2, y1 - y0 + 1, MUTED);
            s_c.fillRect(x1 - 1, y0, 2, y1 - y0 + 1, MUTED);
        } else if (p.a == p.c) {
            s_c.fillRect(X(p.a) - 1, Y(p.b), 2, Y(p.d) - Y(p.b) + 1, MUTED);
        } else {
            s_c.fillRect(X(p.a), Y(p.b) - 1, X(p.c) - X(p.a) + 1, 2, MUTED);
        }
    }
    if (stick) {
        const float sw = stick == 1 ? 9 : 17, sh = stick == 1 ? 17 : 9;
        const int x0 = X(gart::STICK_X - sw / 2), y0 = Y(gart::STICK_Y - sh / 2);
        s_c.fillRect(x0, y0, int(sw), int(sh), ACCENT);
        s_c.drawRect(x0, y0, int(sw), int(sh), BG);
        if (stick == 1) s_c.fillRect(X(gart::STICK_X - 2.5f), y0 + int(sh), 5, 4, MUTED);
        else s_c.fillRect(x0 - 4, Y(gart::STICK_Y - 2.5f), 4, 5, MUTED);
    }
    if (dot >= 0 && dot < 4) {
        const int8_t *q = a == gart::ART_V ? gart::DOT_V[dot] : gart::DOT_H[dot];
        s_c.fillCircle(X(q[0]), Y(q[1]), gart::DOT_R, BAD);
    }
}

// The caption under the plate: two lines. Motor / Pump by the point, "at coupling" / "far end" by A or B.
void gp_caption(const char *l1, const char *l2) {
    const int cx = (gart::PX0 + gart::PX1) / 2;
    if (l1) text(l1, cx, gart::CAP_Y0, &F14, MUTED, textdatum_t::top_center);
    if (l2) text(l2, cx, gart::CAP_Y1, &F14, MUTED, textdatum_t::top_center);
}
void gp_point_caption(int point) {
    gp_caption(point < 2 ? GT(MOTOR) : GT(PUMP), (point & 1) ? GT(FAR_END) : GT(AT_COUPL));
}
gart::Art gp_kind(const guide::State &g) { return g.kind == guide::UNIT ? gart::ART_U : g.vertical ? gart::ART_V : gart::ART_H; }

void gp_lines(const char *const *l, int n, int y, int step, const lgfx::IFont *f, uint32_t c) {
    for (int i = 0; i < n; ++i) text(l[i], gart::RX, y + i * step, f, c);
}

// A big badge with the zone, the figure, the verdict (the verdict: the ISO zone of the point, or why there is none).
void gp_verdict(const guide::Point &p) {
    uint32_t c = p.zone ? ZONE_COL[p.zone == 2 ? 1 : p.zone] : TEXT;   // A and B are both "fit to run": the same green
    const char *l1, *l2 = nullptr;
    if (p.over && p.zone != 4) l1 = GT(V_OVER), l2 = GT(V_OVER2), c = WARN;
    else if (p.zone == 1 || p.zone == 2) l1 = GT(V_OK);
    else if (p.zone == 3) l1 = GT(V_WATCH), l2 = GT(V_WATCH2);
    else if (p.zone == 4) l1 = GT(V_BAD);
    else l1 = GT(V_NONORM), c = MUTED;
    const std::string v = gp_num(p.v);
    if (p.zone) {
        s_c.fillRoundRect(gart::RX, 34, 30, 30, 4, c);
        text(analysis::zone_name(analysis::Zone(p.zone)), gart::RX + 15, 49, &F26, BG, textdatum_t::middle_center);
        text(v, gart::RX + 40, 34, &F18, TEXT);
        text(GT(MMS), gart::RX + 40, 54, &F14, MUTED);
    } else {
        text(v, gart::RX, 34, &F18, TEXT);
        text(GT(MMS), gart::RX + (int)s_c.textWidth(v.c_str(), &F18) + 6, 38, &F14, MUTED);
    }
    text(l1, gart::RX, 80, &F18, c);
    if (l2) text(l2, gart::RX, 102, &F14, MUTED);
}

// A unit: where to put the stick: on the casing, any way up (the largest of the three axes counts). With more than one point: which.
std::string gp_unit_count(const guide::State &g) {
    return std::string(GT(PT_N)) + std::to_string(g.point + 1) + GT(PT_OF) + std::to_string(guide::points(g));
}
void gp_unit_caption(const guide::State &g) {   // under the picture: "Unit", and "point 2 of 3" when there are several
    const bool many = !g.express && guide::points(g) > 1;
    const std::string c = many ? gp_unit_count(g) : std::string();
    gp_caption(GT(CAP_UNIT), many ? c.c_str() : nullptr);
}
// The tachometer while the magnetometer sits on the header: it covers the IR port, so nothing is measured.
void gp_tacho_stub() {
    gp_title(GT(TACHO));
    text(GT(TACHO_1), gart::RX, 40, &F18, WARN);
    text(GT(TACHO_2), gart::RX, 64, &F18, WARN);
    gp_foot(gtext::F_FUNC);
    gp_batt(236, 1);
}

// While the page sets the test up (the mode, the object, the point) the stick has ONE plain screen: the work is done in the browser.
// The address at the bottom is for a page that was closed by mistake: the one the page was opened at, else the stick's own.
// SHOW_STEPS: false puts this screen on the countdown, the measurement and the result too (one place to switch the stick's own steps off).
constexpr bool SHOW_STEPS = true;
std::string browser_addr() {
    std::string a = web::page_addr();
    if (a.empty()) a = net::ap_active() || net::ip().empty() ? "192.168.4.1" : net::ip();
    return a;
}
void gp_browser(const guide::State &g) {
    gp_art(gp_kind(g), true, -1);
    gp_title(GT(IDLE));
    text(GT(BR_1), gart::RX, 30, &F18, TEXT);
    text(GT(BR_2), gart::RX, 54, &F18, TEXT);
    const std::string addr = browser_addr();
    text(ellipsize(addr, 150, &F14), gart::RX, 92, &F14, MUTED);
    gp_foot(gtext::F_EXIT);
}

// The measurement of the device card (meas.h): the same screen for every sensor, drawn over the sensor's own page while the browser measures.
// Hands off + the countdown, the measurement with a bar, the result; the top button leaves (and stops a running one).
void page_meas() {
    const meas::State m = meas::state();
    const char *name = m.sensor == meas::VIB ? GT(M_VIB) : m.sensor == meas::SND ? GT(M_SND) : m.sensor == meas::RPM ? GT(M_RPM) : GT(M_MAG);
    text(name, gart::RX, gart::TITLE_Y, &F18, MUTED);
    switch (m.step) {
    case meas::COUNT:
        if (m.hint == meas::H_NONE) {
            text(m.sensor == meas::RPM ? GT(M_ONMARK) : m.sensor == meas::SND ? GT(M_MIC) : GT(HANDS), 120, 28, &F18, TEXT, textdatum_t::top_center);
            text(std::to_string(m.left), 120, 52, &F44, ACCENT, textdatum_t::top_center);
            if (m.sensor == meas::SND) text(GT(M_QUIET), 120, 100, &F14, MUTED, textdatum_t::top_center);
        } else {
            const bool moved = m.hint == meas::H_MOVED;
            text(moved ? GT(MOVED) : GT(NOSENS), 120, 34, &F18, WARN, textdatum_t::top_center);
            text(moved ? GT(MOVED_1) : GT(NOSENS_2), 120, 62, &F18, WARN, textdatum_t::top_center);
            if (moved) text(GT(MOVED_2), 120, 86, &F18, WARN, textdatum_t::top_center);
        }
        gp_foot(gtext::F_CANCEL);
        break;
    case meas::RUN:
        text(GT(MEASURING), 120, 30, &F26, ACCENT, textdatum_t::top_center);
        text(GT(STILL), 120, 66, &F14, MUTED, textdatum_t::top_center);
        s_c.drawRect(40, 90, 160, 12, MUTED);
        s_c.fillRect(40, 90, std::max(2, int(160 * m.progress)), 12, ACCENT);
        gp_foot(gtext::F_CANCEL);
        break;
    case meas::FAILED: {
        const bool un = m.hint == meas::H_UNSTEADY, sat = m.hint == meas::H_SAT;
        text(sat ? GT(M_SAT) : un ? GT(M_UNST) : GT(M_NODATA), 120, 36, &F26, WARN, textdatum_t::top_center);
        text(sat ? GT(M_SAT2) : un ? GT(M_UNST2) : GT(M_NODATA2), 120, 76, &F14, MUTED, textdatum_t::top_center);
        gp_foot(gtext::F_EXIT);
        break;
    }
    default: {   // DONE
        // The comma and the figures are all in the big font (tools/check_big_glyphs.py keeps it so).
        auto dec = [](std::string s) {
            if (!settings::en())
                for (char &c : s)
                    if (c == '.') c = ',';
            return s;
        };
        auto vel = [&](float x) { return dec(fmt(x < 10 ? "%.2f" : x < 100 ? "%.1f" : "%.0f", x)); };
        std::string v;
        const char *u;
        if (m.sensor == meas::SND) v = dec(fmt("%.1f", m.value)), u = GT(M_DB);
        else if (m.sensor == meas::RPM) v = fmt("%.0f", m.value), u = GT(M_RPMU);
        else if (m.sensor == meas::MAG) v = dec(fmt("%.2f", m.value)), u = GT(M_GAUSS);
        else v = vel(m.value), u = GT(MMS);
        const int w = (int)s_c.textWidth(v.c_str(), &F44);
        const int x = std::max(4, (240 - w - 56) / 2);
        text(v, x, 30, &F44, TEXT);
        text(u, x + w + 6, 52, &F14, MUTED);
        if (m.sensor == meas::VIB) {
            std::string a = std::string("X ") + vel(m.r.axis[0].v_rms_mms) + "   Y " + vel(m.r.axis[1].v_rms_mms) + "   Z " + vel(m.r.axis[2].v_rms_mms);
            text(a, 120, 92, &F14, MUTED, textdatum_t::top_center);
        } else {
            std::string a = std::string(GT(M_SD)) + " ±" + dec(fmt(m.sensor == meas::MAG ? "%.3f" : m.sensor == meas::RPM ? "%.0f" : "%.1f", m.sd));
            text(a, 120, 92, &F14, MUTED, textdatum_t::top_center);
        }
        gp_foot(gtext::F_EXIT);
        break;
    }
    }
    gp_batt(236, 1);
}

// The stick shows the step the page is at; it takes no choices (the top button leaves, and that ends a countdown too).
void page_guide_screens(const guide::State &g) {
    using namespace guide;
    if (!SHOW_STEPS || g.step == CHOOSE || g.step == POINT || g.step == SUMMARY) {
        gp_browser(g);
        gp_batt(236, 1);
        return;
    }
    switch (g.step) {
    case COUNT:
    case MEASURE: {
        gp_art(gp_kind(g), false, g.kind == UNIT ? -1 : g.point);
        if (g.kind == UNIT) gp_unit_caption(g);
        else gp_point_caption(g.point);
        if (g.step == COUNT && g.hint == H_NONE) {
            gp_title(GT(HANDS));
            text(std::to_string(g.left), gart::RX + 72, 44, &F44, ACCENT, textdatum_t::top_center);
        } else if (g.step == COUNT) {
            const bool moved = g.hint == H_MOVED, along = g.hint == H_ALONG;
            gp_title(moved ? GT(MOVED) : along ? GT(ALONG) : GT(NOSENS));
            const char *l[2] = {moved ? GT(MOVED_1) : along ? GT(ALONG_1) : GT(NOSENS_2), moved ? GT(MOVED_2) : along ? GT(ALONG_2) : ""};
            gp_lines(l, l[1][0] ? 2 : 1, 34, 24, &F18, WARN);
        } else {
            gp_title(GT(MEASURING));
            text(GT(STILL), gart::RX, 36, &F14, MUTED);
            s_c.drawRect(gart::RX, 64, 138, 9, MUTED);
            s_c.fillRect(gart::RX, 64, std::max(2, int(138 * g.progress)), 9, ACCENT);
        }
        gp_foot(gtext::F_CANCEL);
        break;
    }
    default: {   // RESULT
        const Point &p = g.pts[g.point];
        gp_art(gp_kind(g), false, g.kind == UNIT ? -1 : g.point);
        if (g.kind == UNIT) gp_unit_caption(g);
        else gp_point_caption(g.point);
        gp_title(GT(RESULT));
        gp_verdict(p);
        gp_foot(gtext::F_EXIT);
        break;
    }
    }
    gp_batt(236, 1);
}

// The old screens: the Cardputer ADV keeps them (its keyboard drives the whole walk, with the status bar on top).
void page_guide_legacy(const acq::Status &, const analysis::Result &) {
    guide::State g = guide::state();
    using namespace guide;
    if (g.kind == UNIT && g.step >= COUNT) {
        page_guide_tall(g);
        return;
    }
    if (g.step != RESULT) status_bar("");   // the result has its own heading and little room
    switch (g.step) {
    case CHOOSE: {
        State show = g;
        show.kind = g.sel == 2 ? UNIT : PUMP;
        show.vertical = g.sel == 1;
        guide_pic(show, 0, 0, 17);
        guide_opts(g, 112, 24, 126, &F14, 20, 4);   // no title: what is to be chosen is clear; the longest word is 117 px wide, the picture ends at x 106
        guide_foot();
        break;
    }
    case POINT: {
        bool any = false;
        for (auto &p : g.pts) any |= p.done;
        guide_pic(g, g.point, 0, 17);
        guide_ab(g, g.point);
        text(guide_name(g, g.point), 236, 16, &F18, TEXT, textdatum_t::top_right);
        if (g.express && g.kind == UNIT) {   // a unit: one place, the stick upright, the USB port down
            text(L("Поставьте стик", "Put the stick"), 236, 37, &F14, ACCENT, textdatum_t::top_right);
            text(L("на корпус", "on the casing"), 236, 51, &F14, ACCENT, textdatum_t::top_right);
        } else if (g.express) {   // one point, the one that can be reached: a few words on how to put the stick
            text(L("Любая точка", "Any point"), 236, 37, &F14, ACCENT, textdatum_t::top_right);
        } else {   // a full measure: always say there are FOUR points (motor and pump, each at the coupling and at the far end), the first time also where the report is
            text(std::string(L("Точка ", "Point ")) + std::to_string(g.point + 1) + L(" из ", " of ") + std::to_string(points(g)), 236, 38, &F14, ACCENT,
                 textdatum_t::top_right);
            if (!any) text((settings::hostname() + ".local").c_str(), 236, 52, &F14, MUTED, textdatum_t::top_right);   // the name the stick answers to now
        }
        if (g.express) guide_opts(g, 114, g.kind == UNIT ? 69 : 54, 124, &F14, 16, 1);   // clear of the lines above and of the foot (y 101)
        else guide_opts(g, 124, any ? 60 : 72, 114, &F14, any ? 21 : 20, 3);   // (the Cardputer only: the stick's full walk is the phone's)
        if (any || g.express) guide_foot();
        break;
    }
    case COUNT:
        guide_pic(g, g.point, 0, 17);
        guide_ab(g, g.point);
        text(guide_name(g, g.point), 236, 20, &F18, TEXT, textdatum_t::top_right);
        if (g.hint != H_NONE) {
            s_c.fillRect(0, 117, 240, 18, BAD);
            text(g.hint == H_ALONG ? L("Стик вдоль вала по рисунку", "Along the shaft, as in the picture")
                 : g.hint == H_MOVED ? L("Прибор сдвинули, ждём снова", "It was moved, starting again") : L("Датчик не отвечает", "The sensor is silent"),
                 120, 118, &F14, TEXT, textdatum_t::top_center);
        } else text(L("синяя: отмена", "blue: cancel"), 120, 117, &F14, MUTED, textdatum_t::top_center);
        text(std::to_string(g.left), 184, 44, &F44, ACCENT, textdatum_t::top_center);
        text(L("Уберите руку", "Hands off"), 184, 94, &F14, TEXT, textdatum_t::top_center);
        break;
    case MEASURE: {
        // The whole screen blinks: seen from afar, nobody takes the stick off.
        bool lit = (esp_timer_get_time() / 500000) % 2 == 0;
        s_c.fillScreen(lit ? ACCENT : BG);
        uint32_t fg = lit ? BG : TEXT;
        text(L("ИДЁТ ЗАМЕР", "MEASURING"), 120, 34, &F26, fg, textdatum_t::top_center);
        text(L("не трогайте стик", "do not touch the stick"), 120, 68, &F18, fg, textdatum_t::top_center);
        s_c.drawRoundRect(40, 98, 160, 14, 4, fg);
        s_c.fillRoundRect(42, 100, std::max(4, int(156 * g.progress)), 10, 3, fg);
        text(L("синяя: отмена", "blue: cancel"), 120, 116, &F14, fg, textdatum_t::top_center);
        break;
    }
    case RESULT: {
        Opt o[3];
        int n = options(g, o);
        const Point &p = g.pts[g.point];
        uint32_t c = p.zone ? ZONE_COL[p.zone] : TEXT;
        const std::string head = guide_name(g, g.point);
        text(head, 4, 1, &F18, TEXT);   // the heading, as on the other screens; the caption beside it
        const int hw = (int)s_c.textWidth(head.c_str(), &F18);
        text((g.kind == guide::UNIT ? std::string() : std::string(guide_where(g.point)) + ", ") + (g.express ? L("экспресс", "express") : L("готово", "done")),
             4 + hw + 8, 6, &F14, ACCENT);
        int x = 4;
        if (p.zone) {
            s_c.fillRoundRect(4, 24, 32, 32, 5, c);
            text(analysis::zone_name(analysis::Zone(p.zone)), 20, 41, &F26, BG, textdatum_t::middle_center);
            x = 44;
        }
        text(vfmt(p.v), x, 27, &F26, TEXT);
        text(L("мм/с", "mm/s"), x + (int)s_c.textWidth(vfmt(p.v).c_str(), &F26) + 6, 38, &F14, MUTED);
        if (p.dir[2] >= 0) {
            const char *w[3] = {g.vertical ? L("Поперёк 1", "Across 1") : L("Вертикально", "Vertical"), g.vertical ? L("Поперёк 2", "Across 2") : L("Поперёк вала", "Across shaft"),
                                L("Вдоль вала", "Along shaft")};
            for (int i = 0; i < 3; ++i) {
                text(w[i], 4, 59 + i * 14, &F14, MUTED);
                text(vfmt(std::max(0.f, p.dir[i])), 136, 59 + i * 14, &F14, TEXT, textdatum_t::top_right);
            }
        } else wrap(p.zone ? L("по мощности, ориентир", "by power, a rough guide") : L("наибольшая из трёх осей", "the largest of three axes"), 4, 59, 136, &F14, MUTED, 14);
        wrap(p.zone == 3 ? L("Следить", "Watch it") : guide_verdict(p, g.express), 146, 24, 92, &F14, c, 14);
        guide_opts(g, 146, 54, 92, &F14, 17, 0);   // a narrow column; the foot starts at y 101
        guide_foot();
        break;
    }
    case SUMMARY: {
        int w = worst(g), n = points(g), y = 20;
        for (int i = 0; i < n; ++i, y += 19) {
            const Point &p = g.pts[i];
            if (i == w) s_c.fillRoundRect(0, y, 240, 18, 3, SURF);
            text(guide_point(g, i), 4, y + 1, &F14, i == w ? TEXT : MUTED);
            text(p.done ? vfmt(p.v) + L(" мм/с", " mm/s") : std::string("—"), 200, y + 1, &F14, i == w ? TEXT : MUTED, textdatum_t::top_right);
            if (p.done && p.zone) {
                s_c.fillRoundRect(212, y + 1, 20, 16, 3, ZONE_COL[p.zone]);
                text(analysis::zone_name(analysis::Zone(p.zone)), 222, y + 9, &F14, BG, textdatum_t::middle_center);
            }
        }
        if (w >= 0) text(guide_verdict(g.pts[w], g.express), 4, 98, &F18, g.pts[w].over && !g.pts[w].zone ? WARN : g.pts[w].zone ? ZONE_COL[g.pts[w].zone] : TEXT);
        text(L("держать: новый замер", "hold: a new one"), 120, 117, &F14, MUTED, textdatum_t::top_center);
        break;
    }
    }
}

void page_guide(const acq::Status &st, const analysis::Result &r) {
    if (board::CARDPUTER) page_guide_legacy(st, r);
    else page_guide_screens(guide::state());
}

// ---------- Network (Cardputer) ----------
// One screen: a short menu (arrows, Enter, Esc) and, after each job, one figure. The lists are on the web page.
enum NetView : int { NV_MENU, NV_PICK, NV_JOIN, NV_CONFIRM, NV_RESULT };
enum NetAct : int { NA_LINK, NA_HOSTS, NA_SUBNETS, NA_PORTS, NA_PICK, NA_COUNT };
std::atomic<int> s_nv{NV_MENU}, s_nsel{0}, s_nact{0};
std::string s_njoin;      // the network being joined (s_mu)
std::string s_nok;        // the network where the user has agreed to send requests (input task only)

std::string count_of(int n, const char *one, const char *few, const char *many, const char *en1, const char *en) {
    if (settings::en()) return n == 1 ? en1 : en;
    int d = n % 10, h = n % 100;
    return d == 1 && h != 11 ? one : d >= 2 && d <= 4 && (h < 12 || h > 14) ? few : many;
}
const char *net_job(int act) { return act == NA_HOSTS ? "hosts" : act == NA_SUBNETS ? "subnets" : act == NA_PORTS ? "ports" : "link"; }
int net_result(const netscan::Summary &sm, int act) { return act == NA_HOSTS ? sm.hosts : act == NA_SUBNETS ? sm.subnets : act == NA_PORTS ? sm.open : sm.inet; }

void net_row(int i, bool on, const std::string &left, const std::string &right) {
    int y = 37 + i * 19;
    if (on) s_c.fillRoundRect(0, y, 240, 19, 4, SURF);
    int w = s_c.textWidth(right.c_str(), &F14);
    std::string l = left;
    while (!l.empty() && s_c.textWidth(l.c_str(), &F18) > 222 - w) {   // whole letters, not bytes
        while (!l.empty() && (l.back() & 0xC0) == 0x80) l.pop_back();
        if (!l.empty()) l.pop_back();
    }
    text(l, 6, y - 1, &F18, on ? ACCENT : TEXT);
    text(right, 234, y + 2, &F14, MUTED, textdatum_t::top_right);
}
void net_bar(float p) {
    s_c.fillRoundRect(20, 76, 200, 8, 4, DIM);
    s_c.fillRoundRect(20, 76, std::max(8, int(200 * std::clamp(p, 0.0f, 1.0f))), 8, 4, ACCENT);
}
void net_hint(const char *t) { text(t, 120, 118, &F14, MUTED, textdatum_t::top_center); }

void net_menu(const netscan::Summary &sm) {
    if (!sm.joined) {
        net::Join j = net::join_state();
        text(L("Сеть не выбрана", "No network chosen"), 120, 40, &F26, TEXT, textdatum_t::top_center);
        text(j == net::Join::TRYING ? L("подключаюсь…", "joining…") : L("KAMERTON работает", "KAMERTON is on"), 120, 76, &F14, MUTED, textdatum_t::top_center);
        net_hint(L("Enter: выбрать сеть", "Enter: choose a network"));
        return;
    }
    text(sm.ssid, 6, 19, &F14, ACCENT);
    text(sm.ip, 234, 19, &F14, MUTED, textdatum_t::top_right);
    const char *const name[NA_COUNT] = {L("Связь", "Link"), L("Сканировать сеть", "Scan the network"), L("Найти подсети", "Find subnets"),
                                        L("Порты", "Ports"), L("Другая сеть", "Another network")};
    for (int i = 0; i < NA_COUNT; ++i) {
        std::string r;
        if (i < NA_PICK) {
            int v = net_result(sm, i);
            if (sm.busy && !strcmp(sm.what, net_job(i))) r = fmt("%.0f %%", sm.progress * 100);
            else if (i == NA_LINK) r = sm.mon && sm.down ? L("обрыв", "down") : v == 1 ? L("интернет есть", "Internet") : v >= 0 ? L("интернета нет", "no Internet") : "";
            else if (v >= 0) r = std::to_string(v);
            if (i == NA_HOSTS && v >= 0 && sm.fresh > 0) r += " +" + std::to_string(sm.fresh);
        }
        net_row(i, i == s_nsel, name[i], r);
    }
}
void net_pick(const netscan::Summary &sm) {
    bool listening = sm.busy && !strcmp(sm.what, "wifi");
    auto v = netscan::wifi_choices();
    text(listening ? L("Ищу сети…", "Looking for networks…") : L("Выберите сеть", "Choose a network"), 6, 19, &F14, ACCENT);
    text(L("Esc: назад", "Esc: back"), 234, 19, &F14, DIM, textdatum_t::top_right);
    if (v.empty()) {
        if (!listening) text(sm.aps < 0 ? "" : L("Сетей не видно. Enter: ещё раз", "No networks. Enter: again"), 120, 66, &F14, MUTED, textdatum_t::top_center);
        return;
    }
    int sel = std::clamp(s_nsel.load(), 0, int(v.size()) - 1), first = std::clamp(sel - 2, 0, std::max(0, int(v.size()) - 5));
    for (int i = 0; i < 5 && first + i < int(v.size()); ++i) {
        const auto &c = v[first + i];
        std::string bars = c.rssi > -60 ? "|||" : c.rssi > -72 ? "||" : "|";
        net_row(i, first + i == sel, c.ssid, (c.open ? L("открытая ", "open ") : "") + bars);
    }
}
void net_joining(const netscan::Summary &sm) {
    std::string name;
    {
        std::lock_guard<std::mutex> l(s_mu);
        name = s_njoin;
    }
    net::Join j = net::join_state();
    const char *t = j == net::Join::OK ? L("Подключено", "Connected") : j == net::Join::BAD_PASS ? L("Пароль не подошёл", "Wrong password")
                  : j == net::Join::NOT_FOUND ? L("Сеть не отвечает", "No answer") : j == net::Join::FAILED ? L("Не подключилось", "Not connected")
                  : L("Подключаюсь…", "Joining…");
    text(t, 120, j == net::Join::OK || j == net::Join::TRYING ? 24 : 30, j == net::Join::OK || j == net::Join::TRYING ? &F26 : &F18, j == net::Join::OK ? ACCENT : j == net::Join::TRYING ? TEXT : WARN, textdatum_t::top_center);
    text(name, 120, 54, &F14, TEXT, textdatum_t::top_center);
    if (j == net::Join::OK) {
        wrap(L("Сканируйте только свою сеть: не чужие и не промышленные.",
               "Scan your own network only: not other people's or industrial ones."), 10, 70, 220, &F14, WARN, 15);
        net_hint(L("Enter: дальше", "Enter: next"));
    } else if (j == net::Join::TRYING) {
        text(L("KAMERTON не выключается,", "KAMERTON stays on,"), 120, 80, &F14, MUTED, textdatum_t::top_center);
        text(L("телефон может мигнуть связью", "the phone may drop for a moment"), 120, 97, &F14, MUTED, textdatum_t::top_center);
    } else {
        net_hint(j == net::Join::BAD_PASS ? L("Enter: ввести снова   Esc: назад", "Enter: type again   Esc: back") : L("Enter: другая сеть", "Enter: another network"));
    }
    (void)sm;
}
void net_confirm(const netscan::Summary &sm) {
    bool ports = s_nact == NA_PORTS;
    text(ports ? L("Активный скан", "Active scan") : sm.ssid.c_str(), 120, 18, &F26, WARN, textdatum_t::top_center);
    wrap(ports ? L("Только в своей сети: не в чужих и не в промышленных сетях.", "Your own network only: never other people's or industrial networks.")
                       : L("Прибор отправит запросы всем адресам. В чужих и промышленных сетях нельзя.", "Requests go to every address. Never in other people's or industrial networks."), 8, 48, 226, &F14, TEXT, 17);
    net_hint(L("Enter: да     Esc: нет", "Enter: yes     Esc: no"));
}
void net_show(const netscan::Summary &sm) {
    int act = s_nact, v = net_result(sm, act);
    bool busy = sm.busy && (!strcmp(sm.what, net_job(act)) || (act == NA_PORTS && !strcmp(sm.what, "hosts")));
    if (act == NA_LINK) {
        bool no_net = sm.mon && sm.down;
        text(sm.inet == 1 && !no_net ? L("Интернет есть", "Internet is on") : sm.inet == 2 && !no_net ? L("Нужен вход", "Login needed")
                 : sm.inet < 0 && busy ? L("Проверяю…", "Checking…") : sm.rtt < 0 && (no_net || !sm.joined) ? L("Нет связи", "No link")
                 : sm.inet < 0 ? "" : L("Интернета нет", "No Internet"), 120, 20, &F26, sm.inet == 1 && !no_net ? ACCENT : sm.inet < 0 ? MUTED : BAD, textdatum_t::top_center);
        std::string ms = std::string(L("шлюз ", "gateway ")) + (sm.rtt >= 0 ? std::to_string(sm.rtt) : std::string("—"));
        if (sm.sat != -2) ms += std::string(L("  спутник ", "  satellite ")) + (sm.sat >= 0 ? std::to_string(sm.sat) : std::string("—"));
        ms += L(" мс", " ms");
        text(ms, 120, 52, &F18, TEXT, textdatum_t::top_center);
        if (sm.mon) {
            int m = (sm.off_s + 59) / 60;
            text(std::string(L("За сутки без связи: ", "Off in 24 h: ")) + std::to_string(m) + L(" мин", " min"), 120, 78, &F14, m ? WARN : MUTED, textdatum_t::top_center);
            text(std::string(L("обрывов: ", "outages: ")) + std::to_string(sm.day_outs), 120, 95, &F14, sm.day_outs ? WARN : MUTED, textdatum_t::top_center);
        } else {
            text(sm.ip + "/" + std::to_string(sm.prefix), 120, 78, &F14, MUTED, textdatum_t::top_center);
            if (!sm.dns.empty()) text("DNS " + sm.dns, 120, 95, &F14, DIM, textdatum_t::top_center);
        }
        net_hint(sm.mon ? L("Enter: не следить   Esc: меню", "Enter: stop   Esc: menu") : L("Enter: следить   Esc: меню", "Enter: watch   Esc: menu"));
        return;
    }
    if (busy) {
        text(act == NA_SUBNETS ? L("Ищу подсети", "Looking for subnets") : !strcmp(sm.what, "ports") ? L("Проверяю порты", "Checking ports") : L("Сканирую сеть", "Scanning"), 120, 34, &F26, TEXT, textdatum_t::top_center);
        net_bar(sm.progress);
        if (!strcmp(sm.what, "ports")) text(std::string(L("открыто ", "open ")) + std::to_string(std::max(0, sm.open)), 120, 92, &F14, ACCENT, textdatum_t::top_center);
        net_hint(L("Enter: остановить   Esc: меню", "Enter: stop   Esc: menu"));
        return;
    }
    text(v >= 0 ? std::to_string(v) : std::string("—"), 120, 24, &F44, ACCENT, textdatum_t::top_center);
    std::string cap = act == NA_HOSTS ? count_of(v, "устройство найдено", "устройства найдено", "устройств найдено", "device found", "devices found")
                    : act == NA_SUBNETS ? count_of(v, "подсеть найдена", "подсети найдено", "подсетей найдено", "subnet found", "subnets found")
                                        : count_of(v, "порт открыт", "порта открыто", "портов открыто", "port open", "ports open");
    text(v >= 0 ? cap : L("нет данных", "no data"), 120, 70, &F18, TEXT, textdatum_t::top_center);
    std::string more;
    if (act == NA_HOSTS && sm.fresh >= 0) {
        more = std::string(L("новых: ", "new: ")) + std::to_string(sm.fresh);
        if (sm.gone) more += std::string(L("   не ответили: ", "   no answer: ")) + std::to_string(sm.gone);
    }
    if (act == NA_PORTS && sm.checked >= 0) more = std::string(L("проверено ", "checked ")) + std::to_string(sm.checked);
    text(more, 120, 93, &F14, sm.fresh > 0 && act == NA_HOSTS ? WARN : MUTED, textdatum_t::top_center);
    net_hint(L("Список — в браузере   Esc: меню", "List: in the browser   Esc: menu"));
}
void page_net_wifi() {
    status_bar(L("Сеть", "Network"));
    netscan::Summary sm = netscan::summary();
    switch (s_nv.load()) {
    case NV_PICK: net_pick(sm); break;
    case NV_JOIN: net_joining(sm); break;
    case NV_CONFIRM: net_confirm(sm); break;
    case NV_RESULT: net_show(sm); break;
    default: net_menu(sm); break;
    }
}

void page_net(const acq::Status &st) {
    status_bar(L("Сеть", "Network"));
    // Own network first: where there is no other, it is the only way in. Three steps for the phone: the network, the password,
    // the address to open; the address in the other network, when there is one, below.
    constexpr int VX = 90;   // the values start here, the labels (1. 2. 3.) end before it
    // One font size on the whole page (F14), rows 18 px apart.
    text(L("1. Wi-Fi", "1. Wi-Fi"), 4, 21, &F14, MUTED);
    text(SETUP_AP_SSID, VX, 21, &F14, ACCENT);
    text(L("2. Пароль", "2. Password"), 4, 39, &F14, MUTED);
    text(settings::ap_pass(), VX, 39, &F14, TEXT);
    text(L("3. Браузер", "3. Browser"), 4, 57, &F14, MUTED);
    text("192.168.4.1", VX, 57, &F14, TEXT);
    const int ys = 84, yv = 118;   // the Cardputer has one more line (SD) at 101
    if (net::connected()) {
        // The address in the router's network is the one nobody can look up easily: its own rows, name then address.
        if (board::KEYBOARD)
            text(fit({net::ip(), net::rssi() ? std::to_string(net::rssi()) + L(" дБм", " dBm") : "", "Wi-Fi " + net::ssid()}, 232, &F14), 4, ys,
                 &F14, MUTED);
        else {
            text(L("Wi-Fi сети", "Wi-Fi network"), 4, 79, &F14, MUTED);
            std::string nm = net::ssid();   // a long name is cut to the width, not dropped
            while (nm.size() > 1 && s_c.textWidth(nm.c_str(), &F14) > 236 - VX) {
                nm.pop_back();
                while (nm.size() > 1 && (uint8_t(nm.back()) & 0xC0) == 0x80) nm.pop_back();   // not in the middle of a letter
                if (nm.size() > 1 && uint8_t(nm.back()) >= 0xC0) nm.pop_back();
            }
            text(nm, VX, 79, &F14, ACCENT);
            text(L("Адрес", "Address"), 4, 97, &F14, MUTED);
            text(net::ip(), VX, 97, &F14, ACCENT);
        }
    } else if (settings::sta()) {
        std::string w = net::ssid();
        if (w.empty()) text(ellipsize(L("Wi-Fi: нет знакомой сети рядом", "Wi-Fi: no known network in range"), 232, &F14), 4, ys, &F14, DIM);
        else if (!board::KEYBOARD) {   // the stick: the name (up to 32 characters) goes on the free line under the sentence
            text(L("Подключаюсь к сети", "Joining the network"), 4, ys, &F14, DIM);
            text(ellipsize(w, 232, &F14), 4, ys + 18, &F14, DIM);
        } else text(ellipsize(L("Подключаюсь к сети ", "Joining the network ") + w, 232, &F14), 4, ys, &F14, DIM);   // the Cardputer has its SD line at 101
    }
    text(std::string("v") + VIBRO_VERSION + (safe_boot::safe_mode() ? L("  безопасный режим", "  safe mode") : ""), 4, yv, &F14,
         safe_boot::safe_mode() ? WARN : DIM);
    text(L("подключено: ", "connected: ") + std::to_string(web::clients()), 236, yv, &F14, MUTED, textdatum_t::top_right);
    if (board::KEYBOARD) {
        if (!settings::sta()) text(L("W: добавить Wi-Fi", "W: add Wi-Fi"), 236, ys, &F14, DIM, textdatum_t::top_right);
        sdcard::State sd = sdcard::state();
        text(sdcard::status_text(settings::en()) + (board::HAS_VIBRO && sd == sdcard::OK ? L(" · S: запись", " · S: record") : ""), 4, 101, &F14,
             sd == sdcard::OK ? MUTED : sd == sdcard::BAD ? WARN : DIM);
    }
}

// A QR code that joins the phone to the device's own Wi-Fi network.
void page_wifi_qr() {
    status_bar("Wi-Fi");
    auto esc = [](const std::string &v) {
        std::string o;
        for (char c : v) {
            if (strchr("\\;,:\"", c)) o += '\\';
            o += c;
        }
        return o;
    };
    std::string url = std::string("WIFI:T:WPA;S:") + esc(SETUP_AP_SSID) + ";P:" + esc(settings::ap_pass()) + ";;";
    // 29 modules at 3 px = 87 px and a 9 px white frame: the code fills its white square (the library only
    // draws whole-pixel modules centred in the box, so the box is sized to the code).
    s_c.qrcode(url.c_str(), 6, 24, 105, 3);
    // Hand-split lines, each fits the 116 px beside the code. The network name and the address stand out.
    static const char *const RU[] = {"Подключение", "к сети", SETUP_AP_SSID, "Потом откройте", "192.168.4.1"};
    static const char *const EN[] = {"Connect to", SETUP_AP_SSID, "network", "Then open", "192.168.4.1"};
    static const int Y[] = {22, 38, 54, 78, 94};
    const bool en = settings::en();
    for (int i = 0; i < 5; ++i)
        text(en ? EN[i] : RU[i], 122, Y[i], &F14, i == (en ? 1 : 2) || i == 4 ? ACCENT : i < 3 ? TEXT : MUTED);
}

// Synchronous speeds for the mains frequency; the nearest one above `rpm` within 10 % slip.
float sync_rpm(float rpm, float mains) {
    for (int pp = 1; pp <= 8; ++pp) {
        float ns = 60.f * mains / pp;
        if (rpm <= ns * 1.002f && rpm >= ns * 0.90f) return ns;
    }
    return 0;
}

// Hz with one decimal, a decimal comma on the Russian screen.
std::string hzfmt(float f) {
    std::string s = fmt("%.1f", f);
    if (!settings::en())
        for (auto &c : s)
            if (c == '.') c = ',';
    return s;
}

// Result of the test sound from the bot (soundtest.h): set and measured frequency per tone.
void page_soundtest(const soundtest::State &t) {
    status_bar("");
    text(std::to_string(t.caught) + L(" из ", " of ") + std::to_string(soundtest::STEPS), 236, 22, &F14,
         t.passed ? ACCENT : WARN, textdatum_t::top_right);
    text(t.passed ? L("ПРОЙДЕН", "PASSED") : t.caught >= 4 ? L("ЧАСТИЧНО", "PARTLY") : L("НЕ ПРОЙДЕН", "FAILED"), 4, 20, &F18,
         t.passed ? ACCENT : t.caught >= 4 ? WARN : BAD);
    for (int i = 0; i < soundtest::STEPS; ++i) {
        const auto &st = t.steps[i];
        bool ok = st.hits >= 2;
        int x = i < 3 ? 4 : 124, y = 44 + (i % 3) * 17;
        text(hzfmt(st.set).substr(0, hzfmt(st.set).size() - (std::fmod(st.set, 1.f) == 0 ? 2 : 0)), x, y, &F14, MUTED);
        text(ok ? hzfmt(st.got) : std::string("—"), x + 112, y, &F14, ok ? TEXT : BAD, textdatum_t::top_right);
    }
    if (t.passed) {   // lines split by hand to fit 232 px
        text(L("Частоты верны, мм/с колонкой", "Frequencies are right; a speaker"), 4, 98, &F14, MUTED);
        text(L("не проверить.", "cannot check mm/s."), 4, 115, &F14, MUTED);
    }
    else wrap(t.reason, 4, 98, 232, &F14, WARN, 17);
}

// Bar from green through amber to red, filled up to `v` (0..1).
void bar(int x, int y, int w, int h, float v) {
    s_c.fillRoundRect(x, y, w, h, 3, SURF);
    int fw = int(std::clamp(v, 0.f, 1.f) * w);
    for (int i = 0; i < fw; ++i) {
        float t = float(i) / (w - 1);
        uint32_t c = t < 0.45f ? 0x49DB55u : t < 0.75f ? 0xFFB600u : 0xFF2400u;
        s_c.drawFastVLine(x + i, y, h, c);
    }
}

void page_sound() {
    status_bar("");
    soundmeter::State m = soundmeter::state();
    if (!m.running) {
        text(L("Микрофон запускается…", "Starting the microphone…"), 120, 56, &F18, MUTED, textdatum_t::top_center);
        return;
    }
    if (m.too_loud) {   // clips even at the lowest gain: no figure is worth showing
        text(L("Слишком громко", "Too loud"), 120, 22, &F26, BAD, textdatum_t::top_center);
        text(L("Измерить уровень нельзя.", "The level cannot be measured."), 120, 62, &F14, TEXT, textdatum_t::top_center);
        text(L("Меряйте вибрацию.", "Measure vibration instead."), 120, 82, &F14, TEXT, textdatum_t::top_center);
        return;
    }
    std::string v = fmt("%.0f", m.dba);
    text(v, 4, 16, &F44, m.quiet || m.probing ? MUTED : TEXT);
    text(L("дБ(A)", "dB(A)"), 8 + (int)s_c.textWidth(v.c_str(), &F44), 38, &F18, MUTED);
    // Right of the level: what the bars mean now, or how to record the background.
    const char *l1, *l2;
    uint32_t c1 = MUTED;
    if (m.over) l1 = L("перегруз:", "overload:"), l2 = L("занижено", "reads low"), c1 = BAD;
    else if (m.probing) l1 = L("подбор", "setting"), l2 = L("уровня…", "level…"), c1 = WARN;
    else if (m.learning) l1 = L("запись", "recording"), l2 = L("фона…", "bg…"), c1 = WARN;
    else if (m.quiet) l1 = L("тихо:", "quiet:"), l2 = L("< 42 дБ(A)", "< 42 dB(A)");
    else if (m.bg) l1 = L("фон", "bg"), l2 = L("вычтен", "removed"), c1 = ACCENT;
    else l1 = board::CARDPUTER ? "Enter:" : L("держать:", "hold:"), l2 = L("запись фона", "record bg");
    text(l1, 236, 24, &F14, c1, textdatum_t::top_right);
    text(l2, 236, 42, &F14, c1, textdatum_t::top_right);
    static const char *const RU[] = {"Кавитация", "Подшипники", "Удары"};
    static const char *const EN[] = {"Cavitation", "Bearings", "Impacts"};
    float vals[3] = {m.cav, m.bear, m.imp};
    for (int i = 0; i < 3; ++i) {
        int y = 68 + i * 22;
        text(settings::en() ? EN[i] : RU[i], 4, y, &F14, m.quiet ? MUTED : TEXT);
        bar(104, y + 3, 132, 11, m.quiet ? 0 : vals[i]);
    }
    // Over the bars: the background recording, step by step.
    static bool was_learning = false;
    if (m.waiting || m.learning) {
        s_c.fillRoundRect(4, 64, 232, 66, 8, SURF);
        s_c.drawRoundRect(4, 64, 232, 66, 8, WARN);
        text(L("Не трогайте прибор", "Hands off the device"), 120, 72, &F18, TEXT, textdatum_t::top_center);
        text(m.learning ? std::string(L("Запись фона…", "Recording background…"))
                        : std::string(L("Запись фона через ", "Background recording in ")) + std::to_string(m.waiting) + L(" с", " s"),
             120, 102, &F14, WARN, textdatum_t::top_center);
    }
    if (was_learning && !m.learning && m.bg) toast(L("Готово", "Done"));
    was_learning = m.learning;
}

// Instructions on a test page while it waits: hand-split lines.
void test_wait(const char *const *ru, const char *const *en, int n, const std::string &foot, uint32_t foot_c) {
    status_bar("");
    text(L("Тест: жду сигнал", "Test: waiting"), 4, 20, &F18, ACCENT);
    for (int i = 0; i < n; ++i) text(settings::en() ? en[i] : ru[i], 4, 44 + i * 17, &F14, TEXT);
    if (!foot.empty()) text(foot, 4, 116, &F14, foot_c);
}

void page_vtest() {
    soundtest::State t = soundtest::state();
    if (t.phase == soundtest::DONE) { page_soundtest(t); return; }
    if (t.phase == soundtest::RUNNING) {
        status_bar("");
        text(L("Тест идёт", "Test running"), 4, 20, &F18, ACCENT);
        text(std::string(L("тон ", "tone ")) + std::to_string(t.current + 1) + "/" + std::to_string(soundtest::STEPS) + ": " +
                 hzfmt(soundtest::TONES[t.current]) + L(" Гц", " Hz"), 4, 46, &F26, TEXT);
        text(std::string(L("поймано ", "caught ")) + std::to_string(t.caught) + L(" из ", " of ") + std::to_string(soundtest::STEPS),
             4, 84, &F14, MUTED);
        text(L("Не трогайте прибор и колонку.", "Do not touch the device or speaker."), 4, 116, &F14, DIM);
        return;
    }
    static const char *const RU[] = {"Положите прибор на колонку,", "в боте: Проверка устройства →", "Звуковой тест виброметра.", "Включите файл."};
    static const char *const EN[] = {"Lay the device on a speaker;", "in the bot: Device check ->", "Vibration meter sound test.", "Play the file."};
    test_wait(RU, EN, 4, "", 0);
}

void page_stest() {
    soundmeter::Test t = soundmeter::test();
    if (t.phase == soundmeter::T_WAIT) {
        static const char *const RU[] = {"В боте: Проверка устройства →", "Звуковой тест шумомера.", "Включите файл в 20–50 см", "от прибора, громко."};
        static const char *const EN[] = {"In the bot: Device check ->", "Sound level meter test.", "Play the file loudly", "20-50 cm from the device."};
        soundmeter::State m = soundmeter::state();
        test_wait(RU, EN, 4, m.running ? fmt(L("сейчас %.0f дБ(A)", "now %.0f dB(A)"), m.dba) : L("микрофон запускается…", "starting the mic…"), MUTED);
        return;
    }
    status_bar("");
    static const char *const SEG_RU[] = {"тишина", "белый шум", "шум 3–8 кГц", "щелчки", "шум 1–4 кГц", "шум +12 дБ"};
    static const char *const SEG_EN[] = {"silence", "white noise", "3-8 kHz noise", "clicks", "1-4 kHz noise", "noise +12 dB"};
    if (t.phase == soundmeter::T_RUN) {
        text(L("Тест идёт", "Test running"), 4, 20, &F18, ACCENT);
        text(std::to_string(t.segment + 1) + "/6: " + (settings::en() ? SEG_EN[t.segment] : SEG_RU[t.segment]), 4, 46, &F26, TEXT);
        text(L("Не двигайте прибор и телефон.", "Keep the device and phone still."), 4, 116, &F14, DIM);
        return;
    }
    int ok = 0;
    for (bool o : t.ok) ok += o;
    text(t.passed ? L("ПРОЙДЕН", "PASSED") : L("НЕ ПРОЙДЕН", "FAILED"), 4, 20, &F18, t.passed ? ACCENT : BAD);
    text(std::to_string(ok) + L(" из ", " of ") + std::to_string(soundmeter::TEST_CHECKS), 236, 22, &F14, t.passed ? ACCENT : WARN,
         textdatum_t::top_right);
    static const char *const RU[] = {"Микрофон", "Кавитация", "Подшипники", "Удары", "Шаг +12 дБ"};
    static const char *const EN[] = {"Microphone", "Cavitation", "Bearings", "Impacts", "Step +12 dB"};
    for (int i = 0; i < soundmeter::TEST_CHECKS; ++i) {
        int y = 44 + i * 17;
        text(settings::en() ? EN[i] : RU[i], 4, y, &F14, MUTED);
        std::string v = i == 0 ? fmt("+%.0f", t.val[0]) + L(" дБ", " dB") : i == 4 ? fmt("%+.1f", t.val[4]) + L(" дБ", " dB")
                                                                                   : fmt("%.0f%%", t.val[i] * 100);
        text(v, 180, y, &F14, TEXT, textdatum_t::top_right);
        text(t.ok[i] ? L("да", "ok") : L("нет", "no"), 236, y, &F14, t.ok[i] ? ACCENT : BAD, textdatum_t::top_right);
    }
}

void page_ttest() {
    tacho::Test t = tacho::test();
    if (t.phase == tacho::T_WAIT) {
        static const char *const RU[] = {"Диск из бота с двумя метками", "на вентилятор или дрель.", "Направьте торец стика", "на диск с 5–15 см."};
        static const char *const EN[] = {"Bot's disk with two marks", "on a fan or a drill. Point", "the end of the stick at it", "from 5-15 cm."};
        tacho::State s = tacho::state();
        test_wait(RU, EN, 4, std::string(L("отражений ИК: ", "IR echoes: ")) + std::to_string(s.echoes), s.echo_now ? ACCENT : DIM);
        return;
    }
    status_bar("");
    if (t.phase == tacho::T_RUN) {
        text(L("Диск узнан", "Disk recognised"), 4, 20, &F18, ACCENT);
        text(std::to_string(t.revs) + "/" + std::to_string(tacho::TEST_REVS) + L(" об.", " revs"), 4, 46, &F26, TEXT);
        text(fmt(L("%.0f об/мин", "%.0f rpm"), t.rpm) + "  " + fmt(L("угол %.0f°", "angle %.0f°"), t.angle), 4, 84, &F14, MUTED);
        return;
    }
    text(t.passed ? L("ПРОЙДЕН", "PASSED") : L("НЕ ПРОЙДЕН", "FAILED"), 4, 20, &F18, t.passed ? ACCENT : BAD);
    text(L("Угол меток", "Mark angle"), 4, 46, &F14, MUTED);
    text(fmt(L("задан %.0f°", "set %.0f°"), tacho::TEST_ANGLE) + "  " + fmt(L("изм. %.1f°", "got %.1f°"), t.angle), 236, 46, &F14,
         t.angle_ok ? ACCENT : BAD, textdatum_t::top_right);
    text(L("Обороты", "Speed"), 4, 66, &F14, MUTED);
    text(fmt(L("%.0f об/мин", "%.0f rpm"), t.rpm), 236, 66, &F14, TEXT, textdatum_t::top_right);
    text(L("Разброс", "Spread"), 4, 86, &F14, MUTED);
    text(fmt("%.1f%%", t.spread), 236, 86, &F14, t.steady_ok ? ACCENT : BAD, textdatum_t::top_right);
    text(L("Угол проверяет отсчёт времени.", "The angle checks the timing."), 4, 116, &F14, DIM);
}

void page_tacho(const analysis::Result &r) {
    status_bar(L("Тахометр", "Tachometer"));
    tacho::State t = tacho::state();
    float vib = r.mo.rpm_hz * 60.f;
    if (t.rpm <= 0 && t.avg <= 0) {
        text(L("ИК", "IR"), 4, 22, &F18, MUTED);
        text("—", 40, 18, &F26, MUTED);
        if (vib > 0) text(std::string(L("по вибрации ", "from vibration ")) + fmt("%.0f", vib), 236, 24, &F14, MUTED, textdatum_t::top_right);
        // Hand-split lines: each one a whole phrase.
        static const char *const RU[] = {"Наклейте белую метку", "на вал. Направьте торец", "стика на метку", "с 5–15 см."};
        static const char *const EN[] = {"Put a white mark", "on the shaft. Point the", "end of the stick at it", "from 5-15 cm."};
        for (int i = 0; i < 4; ++i) text(settings::en() ? EN[i] : RU[i], 4, 46 + i * 16, &F14, TEXT);
        // Answers without a steady rhythm (light, a table): no number, and it says so.
        if (t.echoes > 0 && !t.steady) text(L("нет устойчивого сигнала", "no steady signal"), 4, 116, &F14, WARN);
        else text(std::string(L("отражений ИК: ", "IR echoes: ")) + std::to_string(t.echoes), 4, 116, &F14, t.echo_now ? ACCENT : DIM);
        return;
    }
    // Speed now, big; the vibration estimate and the difference to the right.
    text(t.rpm > 0 ? fmt("%.0f", t.rpm) : "—", 4, 16, &F44, t.rpm > 0 ? TEXT : MUTED);
    text(L("об/мин ИК", "rpm IR"), 236, 20, &F14, ACCENT, textdatum_t::top_right);
    if (vib > 0) {
        text(std::string(L("вибр ", "vib ")) + fmt("%.0f", vib), 236, 36, &F14, MUTED, textdatum_t::top_right);
        if (t.rpm > 0) {
            float d = (vib - t.rpm) / t.rpm * 100.f;
            text(fmt("%+.1f%%", d), 236, 50, &F14, std::fabs(d) < 1.f ? ACCENT : WARN, textdatum_t::top_right);
        }
    }
    // Running graph: 60 s, mean line, +-1 % band.
    const int gx = 4, gy = 66, gw = 232, gh = 38;
    float avg = t.avg > 0 ? t.avg : t.rpm;
    float span = std::max(avg * 0.02f, t.spread * 0.6f);   // +-2 % or the swing, whichever is larger
    auto ypos = [&](float v) { return gy + gh / 2 - int((v - avg) / span * (gh / 2)); };
    int b1 = std::clamp(ypos(avg * 1.01f), gy, gy + gh), b2 = std::clamp(ypos(avg * 0.99f), gy, gy + gh);
    s_c.fillRect(gx, b1, gw, std::max(1, b2 - b1), SURF);
    for (int x = gx; x < gx + gw; x += 6) s_c.drawFastHLine(x, ypos(avg), 3, MUTED);
    int n = int(t.bins.size()), px = -1, py = 0;
    for (int i = 0; i < n; ++i) {
        float v = t.bins[i];
        if (v <= 0) { px = -1; continue; }
        int x = gx + i * (gw - 1) / (n - 1), y = std::clamp(ypos(v), gy, gy + gh);
        if (px >= 0) s_c.drawLine(px, py, x, y, ACCENT);
        else s_c.drawPixel(x, y, ACCENT);
        px = x, py = y;
    }
    // Slip against the synchronous speed, as a load hint; spread.
    // Mains not found yet: 50 Hz, and if no motor speed fits, the 60 Hz of most ships.
    float ns = sync_rpm(avg, r.mo.mains_hz > 0 ? r.mo.mains_hz : 50.f);
    if (ns <= 0 && r.mo.mains_hz <= 0) ns = sync_rpm(avg, 60.f);
    std::string l1;
    uint32_t c1 = MUTED;
    if (ns > 0) {
        float slip = (ns - avg) / ns * 100.f;
        const char *w = slip < 1.f ? L("холостой ход", "no load") : slip <= 5.f ? L("норма", "normal") : L("перегруз?", "overload?");
        c1 = slip < 1.f ? MUTED : slip <= 5.f ? ACCENT : WARN;
        l1 = std::string(L("скольж ", "slip ")) + fmt("%.1f%%", slip) + " · " + w;
    } else {
        l1 = L("скольжение: не асинхронный?", "slip: not induction?");
    }
    text(l1, 4, 106, &F14, c1);
    text(std::string(L("ср ", "avg ")) + fmt("%.0f", avg) + L("  разброс ", "  spread ") + fmt("%.0f", t.spread), 4, 121, &F14, MUTED);
}


// ---------- Boot: title, then the keys of this device ----------
void page_title() {
    const char *name = L("Камертон", "Kamerton");
    text(name, 120, 26, &F44, TEXT, textdatum_t::top_center);
    s_c.fillRect(60, 80, 120, 2, ACCENT);
    text(std::string(L("версия ", "version ")) + VIBRO_VERSION, 120, 92, &F18, MUTED, textdatum_t::top_center);
    text(BOARD_NAME, 120, 116, &F14, MUTED, textdatum_t::top_center);
}

void page_keys() {
    text(L("Как пользоваться", "How to use it"), 4, 4, &F18, ACCENT);
    static const char *const STICK_RU[] = {"Боковая — следующий режим", "Большая — следующий экран", "Большая, держать — стоп-кадр",
                                           "Боковая, держать — назад"};
    static const char *const STICK_EN[] = {"Side button: next mode", "Big button: next screen", "Big, hold: freeze the figures",
                                           "Side, hold: previous mode"};
    static const char *const CP_RU[] = {"← →  режим,  1–4  сразу на режим", "↑ ↓  экраны режима",
                                        "Сеть:  ↑ ↓, Enter, Esc — назад", "W  подключить Wi-Fi по имени"};
    static const char *const CP_EN[] = {"← →  mode,  1–4  jump to a mode", "↑ ↓  screens of the mode",
                                        "Network:  ↑ ↓, Enter, Esc: back", "W  join a Wi-Fi by name"};
    const char *const *l = board::CARDPUTER ? (settings::en() ? CP_EN : CP_RU) : (settings::en() ? STICK_EN : STICK_RU);
    for (int i = 0; i < 4; ++i) text(l[i], 4, 30 + i * 17, &F14, TEXT);
    const bool again = s_page == PAGE_HELP;   // opened from Settings, not at power-on
    text(board::CARDPUTER ? (again ? L("↓  дальше", "↓  next") : L("Любая клавиша — начать", "Any key to start"))
                          : (again ? L("Большая — дальше", "Big button: next") : L("Любая кнопка — начать", "Any button to start")),
         4, 118, &F14, MUTED);
}

// ---------- Standby: a quiet screen: the time and a tip (texts and their widths: main/idle_text.h) ----------
uint32_t s_tip_seen = 0;

void page_standby() {
    static const char *const TIPS[][2] = {
#define X(ru, en) {ru, en},
        IDLE_TIPS(X)
#undef X
    };
    constexpr int N = sizeof(TIPS) / sizeof(TIPS[0]);
    const bool tips = settings::get().idle_tips;
    s_tip_seen = idle::tip_seq();
    s_c.fillRect(0, 0, 240, 24, 0x0E1C32u);
    text(L(IDLE_TITLE), 8, 5, &F14, ACCENT);
    int pct = power::state().pct;
    if (pct >= 0) text(std::to_string(pct) + "%", 232, 5, &F14, MUTED, textdatum_t::top_right);
    tm lt;
    char hm[8] = "";
    const bool clock = idle::local_time(lt);
    if (clock) snprintf(hm, sizeof(hm), "%02d:%02d", lt.tm_hour, lt.tm_min);
    if (!tips) {
        if (clock) text(hm, 120, 71, &F44, TEXT, textdatum_t::middle_center);   // only the time: in the middle of the free area
    } else {
        // The tip: words wrapped to 232 px, one colour, centred. With the time: F14 under it (F26) in 56..118. Without: the biggest of
        // F26, F18, F14 that fits the area 24..112 (tools/check_standby_text.py does the same with the real fonts).
        const char *src = TIPS[idle::tip(N)][settings::en() ? 1 : 0];
        auto wrap_in = [&](const lgfx::IFont *f, std::vector<std::string> &lines) {
            lines.clear();
            std::string cur;
            for (const char *p = src; *p;) {
                const char *e = strchr(p, ' ');
                std::string w = e ? std::string(p, e - p) : std::string(p);
                p = e ? e + 1 : p + w.size();
                std::string t = cur.empty() ? w : cur + " " + w;
                if (!cur.empty() && s_c.textWidth(t.c_str(), f) > 232) { lines.push_back(cur); cur = w; }
                else cur = t;
            }
            if (!cur.empty()) lines.push_back(cur);
            for (auto &l : lines) if (s_c.textWidth(l.c_str(), f) > 232) return false;   // one word wider than the screen
            return true;
        };
        std::vector<std::string> lines;
        const lgfx::IFont *font = &F14;
        int top = 24, bottom = 118;
        if (clock) {
            text(hm, 120, 26, &F26, TEXT, textdatum_t::top_center);
            top = 56, bottom = 118;
            wrap_in(font, lines);
        } else {
            for (const lgfx::IFont *f : {static_cast<const lgfx::IFont *>(&F26), static_cast<const lgfx::IFont *>(&F18)}) {
                if (wrap_in(f, lines) && int(lines.size()) * (s_c.fontHeight(f) - 3) <= bottom - top) { font = f; break; }
            }
            if (font == &F14) wrap_in(font, lines);
        }
        if (lines.size() > 4) lines.resize(4);
        int pitch = s_c.fontHeight(font) - 3;
        if (!clock && !lines.empty()) pitch = std::min(pitch * 7 / 5, std::max(pitch, (bottom - top) / int(lines.size())));   // no time: the lines spread over the free area
        int y = (top + bottom) / 2 - int(lines.size()) * pitch / 2 + pitch / 2;
        for (auto &l : lines) { text(l, 120, y, font, TEXT, textdatum_t::middle_center); y += pitch; }
    }
    text(std::string("v") + VIBRO_VERSION, 4, 120, &F14, DIM);
    text(L(IDLE_WAKE), 236, 120, &F14, MUTED, textdatum_t::top_right);
}

// ---------- Bridge ----------
std::string deg(float v) { return fmt(std::fabs(v) < 10 ? "%.1f°" : "%.0f°", std::fabs(v)); }

// The machine seen from above with the device on it. The front on the picture points the way the real
// front does, as seen on the screen of the lying device.
void ship_scheme(const bridge::Ship &sh, const bridge::State &b) {
    // Bow on the screen: 0 up, 1 right, 2 down, 3 left. The stick's front (IR end) is at the left
    // of its landscape screen, the Cardputer's is the top.
    int d = board::CARDPUTER ? (4 - sh.mount) % 4 : 3 - sh.mount;
    if (settings::get().flip) d = (d + 2) % 4;
    static const int UX[] = {0, 1, 0, -1}, UY[] = {-1, 0, 1, 0};
    const int ux = UX[d], uy = UY[d], vx = -uy, vy = ux;   // unit vectors: to the bow, to starboard
    const bool tall = d % 2 == 0;
    const int cx = 196, cy = 76, half_len = tall ? 41 : 32, hw = tall ? 22 : 20;
    if (tall) {
        text(vx > 0 ? L("Л", "L") : L("П", "R"), cx - hw - 4, 67, &F14, MUTED, textdatum_t::top_right);
        text(vx > 0 ? L("П", "R") : L("Л", "L"), cx + hw + 4, 67, &F14, MUTED, textdatum_t::top_left);
    } else {
        text(vy < 0 ? L("П", "R") : L("Л", "L"), cx, 37, &F14, MUTED, textdatum_t::top_center);
        text(vy < 0 ? L("Л", "L") : L("П", "R"), cx, 98, &F14, MUTED, textdatum_t::top_center);
    }
    // A point of the ship (f to the bow, s to starboard of the middle) on the screen.
    auto X = [&](float f, float s) { return cx + f * ux + s * vx; };
    auto Y = [&](float f, float s) { return cy + f * uy + s * vy; };
    // The body, seen from above.
    auto half = [&](float) { return float(hw); };   // a plain body: straight sides
    for (int f = -half_len; f <= half_len; ++f) {   // fill
        int w = int(half(float(half_len - f) / (2 * half_len)) + 0.5f);
        if (w > 0) s_c.drawLine(int(X(f, -w)), int(Y(f, -w)), int(X(f, w)), int(Y(f, w)), 0x141C33u);
    }
    float px = half(0.f), pf = half_len;
    s_c.drawWideLine(X(pf, -px), Y(pf, -px), X(pf, px), Y(pf, px), 0.8f, MUTED);   // the far end
    for (int i = 1; i <= 40; ++i) {   // outline, smooth
        float t = i / 40.f, x = half(t), f = half_len - t * 2 * half_len;
        s_c.drawWideLine(X(pf, px), Y(pf, px), X(f, x), Y(f, x), 0.8f, MUTED);
        s_c.drawWideLine(X(pf, -px), Y(pf, -px), X(f, -x), Y(f, -x), 0.8f, MUTED);
        px = x, pf = f;
    }
    s_c.drawWideLine(X(pf, -px), Y(pf, -px), X(pf, px), Y(pf, px), 0.8f, MUTED);   // the near end
    // The device: long fore and aft for the stick, across for the Cardputer; the bright edge is its front.
    static const int DF[] = {1, 0, -1, 0}, DS[] = {0, 1, 0, -1};   // the front in ship axes
    const int df = DF[sh.mount], ds = DS[sh.mount], a = board::CARDPUTER ? 6 : 10, w = board::CARDPUTER ? 10 : 6;
    auto box = [&](int near, int far, uint32_t c) {   // across the device, from near to far along its front direction
        float f0 = df * near - ds * w, s0 = ds * near - df * w, f1 = df * far + ds * w, s1 = ds * far + df * w;
        int x0 = int(std::lround(std::min(X(f0, s0), X(f1, s1)))), y0 = int(std::lround(std::min(Y(f0, s0), Y(f1, s1))));
        int x1 = int(std::lround(std::max(X(f0, s0), X(f1, s1)))), y1 = int(std::lround(std::max(Y(f0, s0), Y(f1, s1))));
        s_c.fillRect(x0, y0, x1 - x0, y1 - y0, c);
    };
    box(-a, a, SURF);
    box(a - 2, a, ACCENT);
    // The ball rolls to the low side (2 px a degree): + roll = starboard down, + pitch = stern down.
    if (b.ready) {
        float s = std::clamp(b.roll_now * 2.f, float(-hw + 4), float(hw - 4)), f = -std::clamp(b.pitch_now * 2.f, -30.f, 30.f);
        s_c.drawCircle(int(X(f, s)), int(Y(f, s)), 4, WARN);
    }
}

void page_bridge() {
    status_bar("");
    bridge::State b = bridge::state();
    bridge::Ship sh = bridge::ship();
    ship_scheme(sh, b);
    if (!b.ready) {
        wrap(board::CARDPUTER ? L("Положите прибор плашмя, как на схеме. Жду 10 с.", "Lay it flat as shown. Wait 10 s.")
                              : L("Положите плашмя, как на схеме. Жду 10 с.", "Lay it flat as shown. Wait 10 s."), 4, 24, 136, &F14, MUTED, 17);
        return;
    }
    // Big: this moment. The label line: the mean, free of the rolling.
    auto mean = [&](const char *name, float v, const char *plus, const char *minus) {
        return std::string(name) + L(", ср. ", ", avg ") + deg(v) + (std::fabs(v) < 0.1f ? "" : v > 0 ? plus : minus);
    };
    text(mean(L("Вбок", "Side"), b.heel, L(" вправо", " right"), L(" влево", " left")), 4, 18, &F14, MUTED);
    std::string h = deg(b.roll_now);
    text(h, 4, 32, &F26, TEXT);
    if (std::fabs(b.roll_now) >= 0.1f)
        text(b.roll_now > 0 ? L("вправо", "right") : L("влево", "left"), 10 + (int)s_c.textWidth(h.c_str(), &F26), 42, &F14, MUTED);
    text(mean(L("Вдоль", "Along"), b.trim, L(" назад", " back"), L(" вперёд", " fwd")), 4, 62, &F14, MUTED);
    std::string t = deg(b.pitch_now);
    text(t, 4, 76, &F26, TEXT);
    if (std::fabs(b.pitch_now) >= 0.1f)
        text(b.pitch_now > 0 ? L("назад", "back") : L("вперёд", "fwd"), 10 + (int)s_c.textWidth(t.c_str(), &F26), 86, &F14, MUTED);
    std::string roll = b.roll_t > 0 ? std::string(L("качка ", "roll ")) + fmt("%.1f", b.roll_t) + L(" с ±", " s ±") + deg(b.roll_amp)
                       : b.zeroing > 0 ? std::string(L("уточняю ноль: ", "refining 0: ")) + fmt("%.0f", b.zeroing) + L(" с", " s")
                       : sh.tied       ? std::string(L("качка: считаю период", "roll: finding period"))
                       : sh.here       ? std::string(L("от принятого нуля", "from the set 0"))
                       : board::CARDPUTER ? std::string(L("Enter — принять за 0", "Enter: set as 0"))
                                          : std::string(L("держать кнопку — 0", "hold button: set 0"));
    text(roll, 4, 116, &F14, b.resonance ? BAD : MUTED);
}

void page_sea() {
    status_bar("");
    bridge::State b = bridge::state();
    bridge::Ship sh = bridge::ship();
    if (b.seconds < 40) {
        text(L("Качка", "Motion"), 4, 22, &F18, ACCENT);
        wrap(std::string(L("Собираю данные о качке: ", "Collecting motion data: ")) + fmt("%.0f", b.seconds) + L(" с из 128.", " s of 128."),
             4, 48, 232, &F14, MUTED, 17);
        return;
    }
    auto row = [&](int y, const char *name, const std::string &v, uint32_t c = TEXT) {
        text(name, 4, y, &F14, MUTED);
        text(v, 236, y, &F14, c, textdatum_t::top_right);
    };
    auto per = [&](float t, float a) {
        return t > 0 ? fmt("%.1f", t) + L(" с  ±", " s  ±") + deg(a) : std::string(L("— ±", "— ±")) + deg(a);
    };
    row(20, L("Боковая", "Side roll"), per(b.roll_t, b.roll_amp));
    row(37, L("Продольная", "Fore-aft"), per(b.pitch_t, b.pitch_amp));
    row(54, L("Верт. ускор.", "Vert. accel."), fmt("%.2f g", b.az_rms) + L("  макс ", "  max ") + fmt("%.2f", b.az_max));
    row(71, L("Удары", "Shocks"), std::to_string(b.slams_h) + L(" за час", " per hour"), b.slams_h ? WARN : TEXT);
    std::string gm = sh.beam <= 0 ? L("введите ширину в вебе", "enter beam on the web")
                     : b.gm > 0   ? std::string("~ ") + fmt("%.2f", b.gm) + L(" м (грубо)", " m (rough)")
                                  : L("нужен период качки", "needs a roll period");
    // The ship calculations only when the ship data is entered (the "Ship" profile of the page).
    if (sh.beam <= 0) return;
    row(88, "GM", gm, sh.beam > 0 && b.gm > 0 ? (b.gm < 0.15f ? BAD : TEXT) : DIM);
    if (b.resonance == 1) text(L("Резонанс: качка = 2× период волны", "Parametric resonance: roll = 2× wave"), 4, 112, &F14, BAD);
    else if (b.resonance == 2) text(L("Резонанс: качка = период волны", "Resonance: roll = wave period"), 4, 112, &F14, BAD);
    else if (b.heave_t > 0) text(std::string(L("Период встречи с волной ~ ", "Wave encounter period ~ ")) + fmt("%.1f", b.heave_t) + L(" с", " s"), 4, 112, &F14, DIM);
}

// Hull vibration from the main engine and the propeller: line velocities from the spectrum.
struct Hull {
    uint32_t rev = ~0u;
    float me_rpm = 0, shaft_rpm = 0;
    int cyl = 0, stroke = 4, blades = 0;
} s_hull;

void hull_load() {
    uint32_t r = settings::machine_revision();
    if (r == s_hull.rev) return;
    s_hull = Hull();
    s_hull.rev = r;
    cJSON *o = cJSON_Parse(settings::vessel().c_str());
    auto num = [](cJSON *j, const char *k) { cJSON *v = cJSON_GetObjectItem(j, k); return cJSON_IsNumber(v) ? float(v->valuedouble) : 0.f; };
    if (cJSON_IsObject(o)) {
        cJSON *me = cJSON_GetObjectItem(o, "me");
        if (cJSON_IsObject(me)) {
            s_hull.me_rpm = num(me, "rpm"), s_hull.cyl = int(num(me, "cyl"));
            s_hull.stroke = num(me, "st") == 2 ? 2 : 4;
        }
        float sh = num(o, "sh_rpm"), ratio = num(o, "sh_ratio");
        s_hull.shaft_rpm = sh > 0 ? sh : ratio > 0 && s_hull.me_rpm > 0 ? s_hull.me_rpm / ratio : s_hull.me_rpm;
        s_hull.blades = int(num(o, "prop"));
    }
    cJSON_Delete(o);
}

void page_hull(const analysis::Result &r) {
    status_bar("");
    hull_load();
    text(L("Вибрация основания", "Base vibration"), 4, 18, &F18, ACCENT);
    if (s_hull.me_rpm <= 0 && s_hull.shaft_rpm <= 0) {
        wrap(L("Нужны обороты двигателя, вал и число лопастей: профиль «Судно» на веб-странице.",
               "Needs the engine speed, the shaft and the blades: the \"Ship\" profile on the web page."), 4, 44, 232, &F14, MUTED, 17);
        return;
    }
    if (r.seq == 0 || analysis::line_velocity(10.f) < 0) {
        text(L("Жду спектр…", "Waiting for the spectrum…"), 4, 50, &F14, MUTED);
        return;
    }
    float me_hz = s_hull.me_rpm / 60.f * r.mo.me_scale, sh_hz = s_hull.shaft_rpm / 60.f * r.mo.me_scale;
    struct Row { const char *ru, *en; float hz; };
    Row rows[3] = {{"ГД 1×", "ME 1×", me_hz},
                   {"Зажигание ГД", "ME firing", s_hull.cyl > 0 ? me_hz * s_hull.cyl / (s_hull.stroke == 4 ? 2.f : 1.f) : 0},
                   {"Лопастная", "Blade rate", s_hull.blades > 0 ? sh_hz * s_hull.blades : 0}};
    // The Cardputer's spectrum step is 1.6 Hz: below 10 Hz its figures cannot be trusted.
    bool hidden = false;
    int y = 44;
    for (auto &w : rows) {
        if (w.hz <= 0) continue;
        if (board::CARDPUTER && w.hz < 10) { hidden = true; continue; }
        float v = analysis::line_velocity(w.hz);
        text(settings::en() ? w.en : w.ru, 4, y, &F14, MUTED);
        text(fmt("%.1f", w.hz) + L(" Гц", " Hz"), 130, y, &F14, DIM, textdatum_t::top_right);
        text(v >= 0 ? vfmt(v) + L(" мм/с", " mm/s") : "—", 236, y, &F14, TEXT, textdatum_t::top_right);
        y += 18;
    }
    if (hidden) text(L("Линии ниже 10 Гц не показаны", "Lines below 10 Hz are not shown"), 4, y, &F14, DIM);
    text(std::string(L("всего ", "overall ")) + vfmt(r.v_rms) + L(" мм/с RMS", " mm/s RMS"), 4, 118, &F14, MUTED);
}


// ---------- Magnetometer (stick) ----------
// Texts: mag_text.h (tools/check_mag_text.py measures them against the screen).
enum MagText {
#define X(id, f, ru, en) MT_##id,
    MAG_TEXTS(X)
#undef X
    MT_COUNT
};
const char *const MT_RU[] = {
#define X(id, f, ru, en) ru,
    MAG_TEXTS(X)
#undef X
};
const char *const MT_EN[] = {
#define X(id, f, ru, en) en,
    MAG_TEXTS(X)
#undef X
};
const char *mt(MagText t) { return settings::en() ? MT_EN[t] : MT_RU[t]; }
std::string mtf(MagText t, const std::string &a, const std::string &b = "", const std::string &c = "") {
    // fills %s one by one (the texts have up to three)
    std::string in = mt(t), out;
    const std::string *arg[3] = {&a, &b, &c};
    int k = 0;
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 1 < in.size() && in[i + 1] == 's' && k < 3) out += *arg[k++], ++i;
        else out += in[i];
    }
    return out;
}
std::string mtd(MagText t, int v) {
    char b[64];
    snprintf(b, sizeof b, mt(t), v);
    return b;
}
// Gauss with a decimal comma in Russian: 0,85 / 2,10 / 12,3
std::string gs(float v, bool sign = false) {
    char b[24];
    if (std::fabs(v) < 10) snprintf(b, sizeof b, sign ? "%+.2f" : "%.2f", v);
    else snprintf(b, sizeof b, sign ? "%+.1f" : "%.1f", std::min(std::fabs(v), 99.9f) * (v < 0 ? -1.f : 1.f));
    std::string r = b;
    if (!settings::en()) std::replace(r.begin(), r.end(), '.', ',');
    return r;
}
// Bottom line (the same place and colour as the foot of the choice screens and the graphs): what a long press of the big button does here.
void mag_foot(MagText t) { if (!mag_stub()) text(mt(t), 120, 117, &F14, MUTED, textdatum_t::top_center); }

// The field on a log scale from 0.05 G to 8 G.
float mag_level(float g) {
    if (g <= cfg::MAG_NO_FIELD_GS) return 0;
    return std::clamp(std::log10(g / cfg::MAG_NO_FIELD_GS) / std::log10(8.0f / cfg::MAG_NO_FIELD_GS), 0.f, 1.f);
}

// No sensor on the wires (also while the zero point is being taken): says what to check.
bool mag_wait(const mag::State &m) {
    if (!m.found) {   // the plug: what to do, what to check
        text(mt(MT_STUB), 120, 22, &F18, WARN, textdatum_t::top_center);
        text(mt(MT_WIRES_0), 120, 52, &F14, MUTED, textdatum_t::top_center);
        text(mt(MT_WIRES_1), 120, 68, &F14, MUTED, textdatum_t::top_center);
        text(mt(MT_WIRES_3), 120, 84, &F14, MUTED, textdatum_t::top_center);
        gp_foot(gtext::F_FUNC);
        return true;
    }
    if (m.r.zeroing || !m.r.valid) {
        if (m.saturated) {   // a clipped second cannot be a zero point: it starts again when the field is weaker
            text(mt(MT_TOO_STRONG), 120, 40, &F18, WARN, textdatum_t::top_center);
            text(mt(MT_ZERO_STRONG), 120, 68, &F14, MUTED, textdatum_t::top_center);
            return true;
        }
        text(mt(MT_ZERO), 120, 40, &F18, TEXT, textdatum_t::top_center);
        text(mt(MT_ZERO_S), 120, 68, &F14, MUTED, textdatum_t::top_center);
        return true;
    }
    return false;
}

void page_mag_view() {
    status_bar("");
    mag::State m = mag::state();
    if (mag_wait(m)) { mag_foot(MT_HINT_VIEW); return; }
    const magcalc::Result &r = m.r;
    text(mtf(MT_V_FIELD, gs(r.field)), 4, 16, &F26, TEXT);
    bar(4, 48, 232, 9, mag_level(r.field));
    if (m.saturated) {
        text(mt(MT_TOO_STRONG), 4, 62, &F18, WARN);
    } else {
        text(mt(r.ac_type ? MT_V_AC : MT_V_DC), 4, 62, &F18, TEXT);
        text(r.ac_type ? mtf(MT_V_HZ, [&] { char b[16]; snprintf(b, sizeof b, "%.1f", r.hz); std::string t = b; if (!settings::en()) std::replace(t.begin(), t.end(), '.', ','); return t; }())
                       : std::string("—"),
             236, 62, &F18, r.ac_type ? ACCENT : MUTED, textdatum_t::top_right);
    }
    text(mtf(MT_V_XYZ, gs(r.x, true), gs(r.y, true), gs(r.z, true)), 4, 86, &F14, MUTED);
    mag_foot(MT_HINT_VIEW);
}

void page_mag_sol() {
    status_bar("");
    mag::State m = mag::state();
    if (mag_wait(m)) { mag_foot(MT_HINT_SOL); return; }
    const magcalc::Result &r = m.r;
    magcalc::Judgement j = magcalc::judge(r.field, m.ref);
    std::string ref = gs(m.ref), field = gs(r.field);
    char hz[16];
    snprintf(hz, sizeof hz, "%.0f", r.hz);
    if (m.saturated && j.v != magcalc::V_NONE) j.v = magcalc::V_OK;   // over the range is a field, and a strong one
    if (j.v == magcalc::V_OK) {
        text(mt(MT_S_OK), 4, 14, &F26, 0x49DB55u);
        text(r.ac_type ? mtf(MT_S_AC, hz) : std::string(mt(MT_S_DC)), 4, 42, &F18, TEXT);
        text(m.saturated ? std::string(mt(MT_TOO_STRONG)) : mtf(MT_S_FIELD, field), 4, 60, &F18, m.saturated ? WARN : TEXT);
        bar(4, 84, 232, 7, mag_level(r.field));
        text(m.ref > 0 ? mtf(MT_S_REF_S, ref) : std::string(mt(MT_S_NOREF)), 4, 96, &F14, MUTED);
        mag_foot(MT_HINT_SOL);
    } else if (j.v == magcalc::V_WEAK) {
        text(mt(MT_S_WEAK), 4, 12, &F26, WARN);
        text(mtf(MT_S_FIELD, field), 4, 38, &F18, TEXT);
        text(mtf(MT_S_REF, ref), 4, 56, &F18, TEXT);
        text(mtd(MT_S_WEAKER, j.weaker_pct), 4, 74, &F18, WARN);
        text(mt(MT_S_CHECK), 4, 97, &F14, MUTED);
        mag_foot(MT_HINT_SOL);
    } else {
        text(mt(MT_S_NONE), 4, 16, &F26, BAD);
        text(mt(MT_S_LESS), 4, 44, &F18, TEXT);
        text(mt(MT_S_MAYBE_1), 4, 68, &F14, TEXT);
        text(mt(MT_S_MAYBE_2), 4, 84, &F14, TEXT);
        text(mt(MT_S_NOPROOF), 4, 102, &F14, MUTED);
        mag_foot(MT_HINT_SOL);
    }
}

// The raw recording: its own page, started and stopped by a long press, like the other pages' actions.
void page_mag_rec() {
    status_bar("");
    mag::State m = mag::state();
    if (!m.found) { mag_wait(m); mag_foot(MT_HINT_REC); return; }
    int secs = int((m.rec_ms + 500) / 1000);   // by the sample times: the chip gives about 260 a second, not 200
    text(mt(MT_R_TITLE), 4, 16, &F26, m.recording ? BAD : TEXT);
    if (m.recording) text(mtd(MT_R_ON, secs), 4, 46, &F18, BAD);
    else if (m.rec_have) text(mtd(MT_R_DONE, secs), 4, 46, &F18, ACCENT);
    else text(mt(MT_R_NONE), 4, 46, &F18, MUTED);
    {   // the measured rate, rounded to ten: "about 260 Hz"
        int hz = int(std::lround(m.r.rate / 10.0f)) * 10;
        text(mtf(MT_R_INFO1, std::to_string(hz > 0 ? hz : 200)), 4, 68, &F14, MUTED);
    }
    bool full = !m.recording && m.rec_n >= uint32_t(cfg::MAG_REC_MAX);
    text(full ? std::string(mt(MT_V_FULL)) : std::string(mt(MT_R_INFO2)), 4, 83, &F14, full ? WARN : MUTED);
    if (m.rec_have && !m.recording) text(mt(MT_R_GET), 4, 100, &F14, TEXT);
    mag_foot(m.recording ? MT_HINT_REC_ST : MT_HINT_REC);
}

// ---------------------------------------------------------------------------------------------------------
// Graph pages (stick): Magnetometer, Vibration, Sound level meter, Tachometer. The scale row sits under the top line,
// right: now / 1 / 3 / 10 min (the tachometer: up to 3). A long press of the big button goes to the next scale.
// ---------------------------------------------------------------------------------------------------------
// One layout for all four graphs: the top line, the scale row under it (right), a column of fixed axis letters on the
// left (the lines never enter it), the plot, the time axis row, the foot line.
constexpr int GLX = 4, GX = 28, GW = 208, GY = 22, GH = 92;   // letters column x, plot: x, width, top, height (bottom 113)
constexpr int GROW = 115;                                      // the one line under the plot: the range and the like; the first seconds on a page it is the button foot
constexpr int GLANE = GH / 3;                                 // the three axis letters stand where the lanes of the wave are
constexpr int G_SPAN_S[4] = {0, 60, 180, 600};
constexpr uint32_t AXIS_DIM[3] = {0x6D2400u, 0x246D00u, 0x2449AAu};

// ONE timer for what is only shown at the start of a graph page: the top line with the dots, Wi-Fi and the battery, and the
// button foot under the plot. Both appear on entering and both go out together (4 s); a long press (a new scale) ends it at once.
int64_t s_g_until = 0;
bool g_foot_on() { return esp_timer_get_time() < s_g_until; }
// The top line of a graph page: the function's name and the scale now (the dots, Wi-Fi and the battery for the first seconds,
// and always when the battery is low).
void g_top(int g) {
    if (g_foot_on() || power::state().low) { status_bar(""); return; }
    static const char *const RU[4] = {"сейчас", "1 мин", "3 мин", "10 мин"};
    static const char *const EN[4] = {"now", "1 min", "3 min", "10 min"};
    const Func &fn = FUNCS_ALL[func_of(s_page)];
    text(settings::en() ? fn.en : fn.ru, 4, 2, &F14, TEXT);
    text(settings::en() ? EN[s_gscale[g]] : RU[s_gscale[g]], 236, 2, &F14, ACCENT, textdatum_t::top_right);
}
// The button foot, only while the start timer runs; then the plot has the whole screen.
void g_foot() { if (g_foot_on()) text(L("синяя: дальше, держать: масштаб", "blue: next, hold: scale"), 120, GROW, &F14, MUTED, textdatum_t::top_center); }
// The line under the plot (not while the foot is shown).
void g_row(const std::string &t, int x, uint32_t c, textdatum_t d = textdatum_t::top_left) { if (!g_foot_on()) text(t, x, GROW, &F14, c, d); }

// A graph page while a page in a browser is open and looking: the browser draws the same graphs larger and over the same ten minutes
// (the history is kept in any case), the stick draws none of its own and says so. The big screen of the function (the figure) is not
// touched. When the page is closed or the phone sleeps (6 s without a request) the graph comes back by itself.
bool g_in_browser() { return !board::CARDPUTER && web::page_open(); }
void g_browser() {
    const Func &fn = FUNCS_ALL[func_of(s_page)];
    text(settings::en() ? fn.en : fn.ru, 4, 2, &F14, TEXT);
    text(L("Открыто в браузере", "Open in the browser"), 120, 46, &F18, ACCENT, textdatum_t::top_center);
    text(L("графики на странице", "the graphs are on the page"), 120, 74, &F14, MUTED, textdatum_t::top_center);
    text(L("синяя: дальше, верхняя: выход", "blue: next, top: exit"), 120, GROW, &F14, MUTED, textdatum_t::top_center);
}

// Axis under the plot: a line and three ticks.
void g_axis(int x, int w) {
    s_c.drawFastHLine(x, GY + GH, w, DIM);
    for (int i = 0; i < 3; ++i) s_c.drawFastVLine(x + i * (w - 1) / 2, GY + GH, 3, DIM);
}

// The three axis letters, always in the same place (the data does not move them).
void g_letters(const std::string *name) {
    for (int a = 0; a < 3; ++a) text(name[a], GLX, GY + GLANE * a + 3, &F14, AXIS_COL[a]);
}

float g_nice(float v, float lo) {
    v = std::max(v, lo);
    float e = std::pow(10.f, std::floor(std::log10(v))), m = v / e;
    return (m <= 1.f ? 1.f : m <= 2.f ? 2.f : m <= 5.f ? 5.f : 10.f) * e;
}

struct GPt { float mn, mx, av; bool ok; };
// n records on `width` pixel columns: several records on a column give min/max and the mean; fewer records than
// columns are steps for the band and a straight line between the records for the mean.
template <class F>
void g_columns(int n, int width, F at, GPt *out) {
    for (int c = 0; c < width; ++c) {
        float t0 = float(c) * n / width, t1 = float(c + 1) * n / width;
        int i0 = std::min(n - 1, int(t0)), i1 = std::clamp(int(std::ceil(t1)) - 1, i0, n - 1);
        GPt o = {1e30f, -1e30f, 0, false};
        float sum = 0;
        int k = 0;
        for (int i = i0; i <= i1; ++i) {
            GPt p = at(i);
            if (!p.ok) continue;
            o.mn = std::min(o.mn, p.mn), o.mx = std::max(o.mx, p.mx), sum += p.av, ++k;
        }
        if (k) {
            o.ok = true, o.av = sum / k;
            if (n < width) {
                float ft = (float(c) + 0.5f) * n / width - 0.5f;
                int j = std::clamp(int(std::floor(ft)), 0, n - 1), j2 = std::min(j + 1, n - 1);
                GPt p0 = at(j), p1 = at(j2);
                if (p0.ok && p1.ok) o.av = p0.av + (p1.av - p0.av) * std::clamp(ft - j, 0.f, 1.f);
            }
        }
        out[c] = o;
    }
}

// Three lines on one scale; the columns of an axis come from `fill(a, out)`. band = min/max behind the line.
template <class Fill, class Y>
void g_lines(Fill fill, Y vy, bool band) {
    static GPt cols[GW];
    if (band) {
        for (int a = 0; a < 3; ++a) {
            fill(a, cols);
            for (int c = 0; c < GW; ++c)
                if (cols[c].ok) {
                    int y1 = vy(cols[c].mx), y2 = vy(cols[c].mn);
                    s_c.drawFastVLine(GX + c, y1, std::max(1, y2 - y1 + 1), AXIS_DIM[a]);
                }
        }
    }
    for (int a = 0; a < 3; ++a) {
        fill(a, cols);
        int px = -1, py = 0;
        for (int c = 0; c < GW; ++c) {
            if (!cols[c].ok) { px = -1; continue; }
            int y = vy(cols[c].av);
            if (px >= 0) s_c.drawLine(px, py, GX + c, y, AXIS_COL[a]);
            else s_c.drawPixel(GX + c, y, AXIS_COL[a]);
            px = GX + c, py = y;
        }
    }
}

void page_g_mag() {
    g_top(0);
    mag::State m = mag::state();
    if (mag_wait(m)) { g_foot(); return; }
    g_axis(GX, GW);
    static const std::string NM[3] = {"X", "Y", "Z"};
    g_letters(NM);
    const int sc = s_gscale[0];
    float span = 0.05f;
    if (sc == 0) {
        static float live[history::NOW_N][3];
        int n = history::mag_now(live, history::NOW_N);
        for (int i = 0; i < n; ++i)
            for (int a = 0; a < 3; ++a) span = std::max(span, std::fabs(live[i][a]));
        span = g_nice(span * 1.1f, 0.05f);
        s_c.drawFastHLine(GX, GY + GH / 2, GW, SURF);
        auto vy = [&](float v) { return GY + GH / 2 - int(std::clamp(v / span, -1.f, 1.f) * (GH / 2 - 1)); };
        for (int a = 0; a < 3; ++a) {
            int px = -1, py = 0;
            for (int i = 0; i < n; ++i) {
                int x = GX + GW - 1 - (n - 1 - i) * (GW - 1) / (history::NOW_N - 1);
                int y = vy(live[i][a]);
                if (px >= 0) s_c.drawLine(px, py, x, y, AXIS_COL[a]);
                px = x, py = y;
            }
        }
    } else {
        const history::MagSec *sec = nullptr;
        int n = history::mag_sec(sec, G_SPAN_S[sc]);
        for (int i = 0; i < n; ++i)
            if (sec[i].ok)
                for (int a = 0; a < 3; ++a) span = std::max({span, std::fabs(sec[i].mn[a]), std::fabs(sec[i].mx[a])});
        span = g_nice(span * 1.1f, 0.05f);
        s_c.drawFastHLine(GX, GY + GH / 2, GW, SURF);
        auto vy = [&](float v) { return GY + GH / 2 - int(std::clamp(v / span, -1.f, 1.f) * (GH / 2 - 1)); };
        auto fill = [&](int a, GPt *out) { g_columns(n, GW, [&](int i) { return GPt{sec[i].mn[a], sec[i].mx[a], sec[i].av[a], sec[i].ok}; }, out); };
        if (n) g_lines(fill, vy, true);
    }
    g_row(std::string("±") + gs(span) + L(" Гс", " G"), 120, MUTED, textdatum_t::top_center);
    g_foot();
}

void page_g_vib(const acq::Status &st, const analysis::Result &r) {
    g_top(1);
    if (!st.running) {
        text(st.error.empty() ? L("датчик не запущен", "sensor not running") : msg(st.error), 120, 60, &F18, WARN, textdatum_t::top_center);
        g_foot();
        return;
    }
    // The letters are English on both languages: V H A (vertical, horizontal, axial) once gravity is seen, else X Y Z.
    std::string nm[3];
    for (int a = 0; a < 3; ++a) nm[a] = r.ori.known ? orient::letter(r.ori.role[a], true) : AXIS_NAME[a];
    g_letters(nm);
    const int sc = s_gscale[1];
    if (sc == 0) {
        float span = wave_lanes(r, GX, GW, GY, GLANE);
        if (span > 0) g_row(fmt("±%.3f g", span), 120, MUTED, textdatum_t::top_center);
    } else {
        const history::VibSec *sec = nullptr;
        int n = history::vib_sec(sec, G_SPAN_S[sc]);
        float top = 0.5f;
        for (int i = 0; i < n; ++i)
            if (sec[i].ok)
                for (int a = 0; a < 3; ++a) top = std::max(top, sec[i].v[a]);
        top *= 1.1f;
        const bool zones = r.iso_cd > 0;
        if (zones) top = std::max(top, r.iso_cd * 1.25f);
        auto vy = [&](float v) { return GY + GH - 1 - int(std::clamp(v / top, 0.f, 1.f) * (GH - 1)); };
        if (zones) {   // from below: normal, watch, repair (the speed grows upward)
            int yb = vy(r.iso_bc), yc = vy(r.iso_cd);
            s_c.fillRect(GX, yb, GW, GY + GH - yb, 0x002400u);
            s_c.fillRect(GX, yc, GW, std::max(0, yb - yc), 0x242400u);
            s_c.fillRect(GX, GY, GW, std::max(0, yc - GY), 0x240000u);
        }
        g_axis(GX, GW);
        auto fill = [&](int a, GPt *out) { g_columns(n, GW, [&](int i) { return GPt{sec[i].v[a], sec[i].v[a], sec[i].v[a], sec[i].ok}; }, out); };
        if (n) g_lines(fill, vy, false);
        g_row(std::string("0-") + vfmt(top) + L(" мм/с", " mm/s"), 120, MUTED, textdatum_t::top_center);
        if (zones) {
            const char *z = r.v_rms >= r.iso_cd ? L("ремонт", "repair") : r.v_rms >= r.iso_bc ? L("следить", "watch") : L("норма", "normal");
            uint32_t zc = r.v_rms >= r.iso_cd ? BAD : r.v_rms >= r.iso_bc ? WARN : 0x49DB55u;
            g_row(z, 236, zc, textdatum_t::top_right);
        }
    }
    g_foot();
}

// Level colour: blue (quiet), teal, yellow, red (loud) over the range lo..hi dB (main/snd_scale.h: it follows the level of the whole picture).
uint32_t g_heat(float db, snd_scale::Range rg) {
    static const struct { float t; int r, g, b; } S[] = {{0.f, 0, 0, 100}, {0.25f, 0, 140, 170}, {0.5f, 255, 219, 0}, {1.f, 255, 36, 0}};
    float t = snd_scale::pos(db, rg);
    for (int i = 1; i < 4; ++i)
        if (t <= S[i].t) {
            float u = (t - S[i - 1].t) / (S[i].t - S[i - 1].t);
            auto mix = [&](int a, int b) { return int(a + (b - a) * u); };
            return uint32_t(mix(S[i - 1].r, S[i].r) << 16 | mix(S[i - 1].g, S[i].g) << 8 | mix(S[i - 1].b, S[i].b));
        }
    return 0xFF2400u;
}

void page_g_snd() {
    constexpr int GX = 4, GW = 232;   // no axis letters here: the plot takes the whole width
    g_top(2);
    soundmeter::State m = soundmeter::state();
    if (!m.running) {
        text(L("Микрофон запускается…", "Starting the microphone…"), 120, 60, &F18, MUTED, textdatum_t::top_center);
        g_foot();
        return;
    }
    const int sc = s_gscale[2], NB = soundmeter::NBANDS;
    // The frequencies stand in the letters column (right-aligned), on the axis of the bands.
    struct { float hz; const char *ru, *en; } F_[] = {{8000, "8к", "8k"}, {1000, "1к", "1k"}, {100, "100", "100"}};
    if (sc == 0) {
        // The bars are a 60 dB window that slides up for a loud room (the old 20..80 dB until a band passes 77); the colours follow the picture.
        snd_scale::Hist hist;
        float mx = 0.f;
        for (int i = 0; i < NB; ++i) { hist.add(m.band[i]); mx = std::max(mx, m.band[i]); }
        static snd_scale::Range s_rg{0.f, 0.f};
        s_rg = snd_scale::follow(s_rg, snd_scale::range(hist));
        const float top = snd_scale::bar_top(mx), bot = snd_scale::bar_bottom(top);
        for (int i = 0; i < NB; ++i) {
            float t = std::clamp((m.band[i] - bot) / (top - bot), 0.f, 1.f);
            int h = int(t * (GH - 1)), x0 = GX + i * GW / NB, x1 = GX + (i + 1) * GW / NB;
            if (h > 0) s_c.fillRect(x0, GY + GH - h, std::max(1, x1 - x0 - 1), h, g_heat(m.band[i], s_rg));
        }
        if (top > snd_scale::BAR_TOP_MIN) g_row(fmt("%.0f", bot) + "…" + fmt("%.0f", top) + L(" дБ", " dB"), 120, MUTED, textdatum_t::top_center);
        g_axis(GX, GW);
        for (auto &f : F_) {   // along the band axis (left to right): 100 Hz, 1 kHz, 8 kHz
            int x = GX + int(soundmeter::band_pos(f.hz) * GW / NB);
            const char *t = settings::en() ? f.en : f.ru;
            if (f.hz == 8000) g_row(std::string(t) + L(" кГц", " kHz"), GX + GW, MUTED, textdatum_t::top_right);
            else if (f.hz == 1000) g_row(t, x, MUTED, textdatum_t::top_center);
            else g_row(std::string(t) + L(" Гц", " Hz"), GLX, MUTED);
        }
    } else {
        const history::SndSec *sec = nullptr;
        int n = history::snd_sec(sec, G_SPAN_S[sc]);
        // The colours cover what is on the map: the quiet part (10th percentile) to just over the loudest band.
        snd_scale::Hist hist;
        for (int i = 0; i < n; ++i)
            if (sec[i].ok)
                for (int b = 0; b < NB; ++b) hist.add(sec[i].db2[b] * 0.5f);
        static snd_scale::Range s_rg{0.f, 0.f};
        static int s_rg_sc = -1;
        if (s_rg_sc != sc) s_rg = {0.f, 0.f}, s_rg_sc = sc;
        s_rg = snd_scale::follow(s_rg, snd_scale::range(hist));
        for (int c = 0; c < GW; ++c) {
            float t0 = float(c) * n / GW, t1 = float(c + 1) * n / GW;
            int i0 = std::min(n - 1, int(t0)), i1 = std::clamp(int(std::ceil(t1)) - 1, i0, n - 1);
            for (int row = 0; row < GH; ++row) {   // a pixel row of the map is a band
                int b = row * NB / GH, v = -1;
                for (int i = i0; i <= i1; ++i)
                    if (sec[i].ok) v = std::max<int>(v, sec[i].db2[b]);
                if (v >= 0) s_c.drawPixel(GX + c, GY + GH - 1 - row, g_heat(v * 0.5f, s_rg));
            }
        }
        g_axis(GX, GW);
        for (auto &f : F_) {
            int y = GY + GH - 1 - int(soundmeter::band_pos(f.hz) * GH / NB);
            const char *t = settings::en() ? f.en : f.ru;
            int ty = std::clamp(y - 9, GY, GY + GH - 14);
            for (int dy = -1; dy <= 1; ++dy)   // a thin dark outline round the letters so they read over the colours (no plate)
                for (int dx = -1; dx <= 1; ++dx)
                    if (dx || dy) text(t, GX + 2 + dx, ty + dy, &F14, 0x000000u, textdatum_t::top_left);
            text(t, GX + 2, ty, &F14, TEXT, textdatum_t::top_left);
        }
        g_row(fmt("%.0f", s_rg.lo) + "…" + fmt("%.0f", s_rg.hi) + L(" дБ: синий…красный", " dB: blue…red"), 236, MUTED, textdatum_t::top_right);
    }
    g_foot();
}

void page_g_tacho() {
    constexpr int GX = 4, GW = 232;   // no axis letters here: the plot takes the whole width
    g_top(3);
    const int sc = s_gscale[3];
    tacho::State t = tacho::state(true);
    int n = sc == 0 ? 60 : sc == 1 ? tacho::BINS : tacho::HIST;
    if (t.hist.size() < size_t(n)) { g_foot(); return; }
    const float *bins = t.hist.data() + (t.hist.size() - n);
    double sum = 0;
    int cnt = 0;
    float lo = 1e30f, hi = 0;
    for (int i = 0; i < n; ++i)
        if (bins[i] > 0) sum += bins[i], ++cnt, lo = std::min(lo, bins[i]), hi = std::max(hi, bins[i]);
    if (!cnt) {
        if (t.echoes) text(L("нет устойчивого сигнала", "no steady signal"), 120, 62, &F14, MUTED, textdatum_t::top_center);
        else text(L("нет метки", "no mark"), 120, 60, &F18, MUTED, textdatum_t::top_center);
        g_foot();
        return;
    }
    float avg = float(sum / cnt);
    float span = std::max(avg * 0.02f, std::max(avg - lo, hi - avg) * 1.15f);
    auto vy = [&](float v) { return GY + GH / 2 - int(std::clamp((v - avg) / span, -1.f, 1.f) * (GH / 2 - 1)); };
    int b1 = vy(avg * 1.01f), b2 = vy(avg * 0.99f);
    s_c.fillRect(GX, b1, GW, std::max(1, b2 - b1), 0x002400u);   // green: within 1 % of the mean
    for (int x = GX; x < GX + GW; x += 6) s_c.drawFastHLine(x, vy(avg), 3, MUTED);
    g_axis(GX, GW);
    static GPt cols[GW];
    g_columns(n, GW, [&](int i) { return GPt{bins[i], bins[i], bins[i], bins[i] > 0}; }, cols);
    for (int c = 0; c < GW; ++c)
        if (cols[c].ok && cols[c].mx > cols[c].mn) {
            int y1 = vy(cols[c].mx), y2 = vy(cols[c].mn);
            s_c.drawFastVLine(GX + c, y1, std::max(1, y2 - y1 + 1), 0x006D55u);
        }
    int px = -1, py = 0;
    for (int c = 0; c < GW; ++c) {
        if (!cols[c].ok) { px = -1; continue; }
        int y = vy(cols[c].av);
        if (px >= 0) s_c.drawLine(px, py, GX + c, y, ACCENT);
        else s_c.drawPixel(GX + c, y, ACCENT);
        px = GX + c, py = y;
    }
    g_row(fmt("%.0f", avg) + L(" об/мин", " rpm"), 120, TEXT, textdatum_t::top_center);
    float pct = (hi - lo) / 2 / avg * 100.f;
    g_row(std::string("±") + fmt("%.1f", pct) + " %", 236, pct <= 1.f ? ACCENT : WARN, textdatum_t::top_right);
    g_foot();
}

void render(const analysis::Result &r) {
    if (s_hold) return;
    {   // entering a graph page: its button foot shows for a few seconds
        static int last = -1;
        int p = s_page;
        if (p != last) { last = p; if (is_graph(p)) s_g_until = esp_timer_get_time() + 4000000; }
    }
    std::lock_guard<std::mutex> fb(s_fb_mu);
    acq::Status st = acq::status(acq::main_ch());
    s_c.fillScreen(BG);
    if (idle::active()) { page_standby(); s_c.pushSprite(0, 0); return; }
    bool entry;
    std::string et, ev, eh;
    {
        std::lock_guard<std::mutex> l(s_mu);
        entry = s_entry;
        et = s_entry_title, ev = s_entry_value, eh = s_entry_hint;
    }
    if (entry) {
        text(et, 4, 4, &F18, ACCENT);
        s_c.drawRoundRect(2, 34, 236, 34, 4, MUTED);
        // the end of a long value stays visible
        std::string shown = ev;
        while (!shown.empty() && s_c.textWidth((shown + "_").c_str(), &F18) > 226) shown.erase(0, 1);
        text(shown + "_", 8, 42, &F18, TEXT);
        wrap(eh, 4, 78, 232, &F14, MUTED, 18);
        s_c.pushSprite(0, 0);
        return;
    }
    if (meas::shown()) {
        page_meas();
    } else switch (s_page.load()) {
    case 0: page_overview(st, r); break;
    case 1: page_spectrum(r); break;
    case PAGE_AXES: page_axes(st, r); break;
    case PAGE_GUIDE: page_guide(st, r); break;
    case PAGE_NET_WIFI: page_net_wifi(); break;
    case PAGE_TACHO: if (tacho_blocked()) gp_tacho_stub(); else page_tacho(r); break;
    case PAGE_SOUND: page_sound(); break;
    case PAGE_VTEST: if constexpr (!board::CARDPUTER) page_vtest(); break;
    case PAGE_STEST: page_stest(); break;
    case PAGE_TTEST: if (tacho_blocked()) gp_tacho_stub(); else page_ttest(); break;
    case PAGE_WIFI_QR: page_wifi_qr(); break;
    case PAGE_TITLE: page_title(); break;
    case PAGE_KEYS: case PAGE_HELP: page_keys(); break;
    case PAGE_BRIDGE: page_bridge(); break;
    case PAGE_SEA: page_sea(); break;
    case PAGE_HULL: page_hull(r); break;
    case PAGE_MAG_REC: if constexpr (mag::AVAILABLE) page_mag_rec(); break;
    case PAGE_MAG_VIEW: if constexpr (mag::AVAILABLE) page_mag_view(); break;
    case PAGE_MAG_SOL: if constexpr (mag::AVAILABLE) page_mag_sol(); break;
    case PAGE_G_MAG: if constexpr (history::AVAILABLE) { if (g_in_browser()) g_browser(); else page_g_mag(); } break;
    case PAGE_G_VIB: if constexpr (history::AVAILABLE) { if (g_in_browser()) g_browser(); else page_g_vib(st, r); } break;
    case PAGE_G_SND: if constexpr (history::AVAILABLE) { if (g_in_browser()) g_browser(); else page_g_snd(); } break;
    case PAGE_G_TACHO: if constexpr (history::AVAILABLE) { if (tacho_blocked()) gp_tacho_stub(); else if (g_in_browser()) g_browser(); else page_g_tacho(); } break;
    default: page_net(st); break;
    }
    std::string toast;
    {
        std::lock_guard<std::mutex> l(s_mu);
        if (esp_timer_get_time() < s_toast_until) toast = s_toast;
    }
    if (!toast.empty()) {
        s_c.fillRoundRect(20, 46, 200, 40, 8, SURF);
        text(toast, 120, 56, &F18, TEXT, textdatum_t::top_center);
    }
    s_c.pushSprite(0, 0);
}

void task(void *) {
    uint8_t rot = 255, bright = 255;
    uint32_t last_seq = ~0u, last_rev = 0;
    int64_t last_draw = 0, blink_until = 0;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(50));
        Config c = settings::get();
        uint8_t want_rot = landscape(c.flip);
        if (want_rot != rot) { rot = want_rot; M5.Display.setRotation(rot); last_rev = 0; }
        const bool standby = idle::active();
        {   // standby changes the screen and the sensors; waking redraws everything and restores the brightness
            static bool was = false;
            if (standby != was) { was = standby; ++s_rev; bright = 255; }
        }
        {   // deep standby: the screen itself sleeps (backlight off, panel in sleep mode); waking brings it back
            static bool dwas = false;
            bool d = idle::deep();
            if (d != dwas) {
                dwas = d;
                std::lock_guard<std::recursive_mutex> l(bus::i2c);
                if (d) { M5.Display.setBrightness(0); M5.Display.sleep(); bright = 0; }
                else { M5.Display.wakeup(); bright = 255; last_rev = 0; ++s_rev; }
            }
        }
        if (idle::deep()) { idle::tick(false); continue; }   // nothing is drawn; the buttons are read by the input task
        uint8_t want_bright = standby || bridge::dim_now(bridge::mode(), idle::since_use_us()) ? 8 : uint8_t(c.brightness * 51);
        if (want_bright != bright && !s_hold && esp_timer_get_time() >= blink_until) {
            bright = want_bright;
            std::lock_guard<std::recursive_mutex> l(bus::i2c);   // backlight may sit on the power chip
            M5.Display.setBrightness(bright);
        }
        int64_t now = esp_timer_get_time();
        int page = s_page;
        // A device not met before has joined the network: say so on any screen and blink.
        if (netscan::AVAILABLE) {
            if (int n = netscan::take_alert()) {
                toast((settings::en() ? "New devices: " : "Новых устройств: ") + std::to_string(n));
                blink_until = now + 3000000;
            }
            if (uint8_t b = (now / 250000) % 2 ? 20 : 255; now < blink_until && b != bright) {
                bright = b;
                std::lock_guard<std::recursive_mutex> l(bus::i2c);
                M5.Display.setBrightness(bright);
            }
        }
        {   // standby only when nothing must be interrupted: a measurement, a recording, a test, typing, a firmware update
            auto gs = guide::state().step;
            bool measuring = page == PAGE_GUIDE && (gs == guide::COUNT || gs == guide::MEASURE);
            bool typing; { std::lock_guard<std::mutex> l(s_mu); typing = s_entry; }
            bool graph_busy = is_graph(page) && idle::since_use_us() < 15LL * 60 * 1000000;   // a graph needs minutes: no standby for 15 minutes after the last press
            int pf = func_of(page);
            bool on_page = !board::CARDPUTER && web::page_open() && (page == PAGE_GUIDE || ((pf == 0 || pf == 1 || pf == 2 || pf == FUNC_MAG) && idle::since_use_us() < 15LL * 60 * 1000000));   // the work and the graphs go on in the page: no standby for 15 minutes after the last press (the heat limit stays)
            bool busy = graph_busy || s_hold || measuring || meas::shown() || on_page || typing || web::busy() || soundtest::showing() || (mag::AVAILABLE && mag::rec_running());
            idle::tick(busy);
        }
        {   // the graphs' history belongs to a function: leaving it drops it (and the scales start from "now")
            static int hist_f = -2;
            int f = func_of(page);
            if (f != hist_f) {
                if (history::AVAILABLE) history::set_func(f == FUNC_MAG ? history::MAG : f == 0 ? history::VIB : f == 2 ? history::SND : -1);
                if (hist_f == 1 && tacho::AVAILABLE) tacho::reset();
                for (auto &sc : s_gscale) sc = 0;
                hist_f = f;
            }
        }
        {   // the stick on a measurement screen waits for the page; a page that has gone quiet (and nothing measured) lets it go back to the Vibrometer
            static int64_t entered = 0;
            static int was_guide = 0;
            if (page == PAGE_GUIDE && !board::CARDPUTER) {
                if (!was_guide) entered = now;
                was_guide = 1;
                if (guide::abandoned(guide::state(), now, web::state_seen_us(), entered)) s_page = page = 0, ++s_rev, was_guide = 0;
            } else was_guide = 0;
        }
        if (mag_stub() && page != magpages::show(false, page, PAGE_MAG_VIEW)) s_page = page = PAGE_MAG_VIEW, ++s_rev;   // the sensor went while the stick stood on another page: back to the plug
        // Sensors of a function run only while its pages are shown; a test waits only on its own page.
        bool ir = (page == PAGE_TACHO || page == PAGE_G_TACHO || page == PAGE_TTEST) && !s_hold && !standby && !tacho_blocked(), mic = (page == PAGE_SOUND || page == PAGE_G_SND || page == PAGE_STEST) && !s_hold && !standby;
        if (tacho::AVAILABLE && tacho::enabled() != ir) tacho::enable(ir);
        if (tacho::AVAILABLE) tacho::test_enable(page == PAGE_TTEST && !tacho_blocked());
        if (mag::AVAILABLE) {   // the tachometer's screens look every second or two if the magnetometer is on the header; not while the IR receiver sees the mark (then the port is free and the bus is left alone)
            bool look = func_of(page) == 1 && tacho::AVAILABLE && !s_hold && !standby;
            if (look && tacho::enabled()) look = !tacho::state().echo_now;
            mag::probe(look);
        }
        if (!board::HAS_PSRAM) analysis::idle(mic || soundmeter::active());
        bridge::enable(func_of(page) == 3);   // Cardputer: the bridge only on its screens
        if (mag::AVAILABLE) { bool on = (func_of(page) == FUNC_MAG || (func_of(page) == FUNC_PUMP && !guide::mag_skipped())) && !s_hold && !standby; if (mag::enabled() != on) mag::enable(on); }
        if (soundmeter::enabled() != mic) soundmeter::enable(mic);
        soundmeter::test_enable(page == PAGE_STEST);
        if (page != PAGE_VTEST && soundtest::showing()) soundtest::dismiss();
        // Test build only (-DKMTN_MAG_BOOT_TEST=ON): no buttons are needed to walk through the Magnetometer screens.
#ifdef KMTN_MAG_BOOT_TEST
        {   // 200 s round: Live view, Solenoid, Recording (started and stopped like a long press), again
            static int seg = -1, rec_step = 0;
            double t = double(now - s_boot_us) / 1e6;
            if (t > 4) {
                double ph = std::fmod(t - 4, 200.0);
                int want = ph < 60 ? 0 : ph < 100 ? 1 : 2;
                if (want != seg) seg = want, s_page = page = want == 0 ? PAGE_MAG_VIEW : want == 1 ? PAGE_MAG_SOL : PAGE_MAG_REC, ++s_rev;
                if (want == 2 && ph > 110 && ph < 140 && rec_step == 0 && mag::state().found) rec_step = 1, mag::rec_toggle();
                if (want == 2 && ph >= 140 && rec_step == 1) rec_step = 2, mag::rec_toggle();
                if (want == 0) rec_step = 0;
            }
        }
#endif
        // Boot: the title for 2.5 s, then the key hint until a key (or half a minute).
        {   // a test is shown only while the browser that started it is there; without one it ends by itself
            static int64_t gone = 0;
            if (is_test(page) && web::clients() == 0) {
                if (!gone) gone = now;
                if (now - gone > 8000000) { int b = s_test_back; s_page = page = (b > 0 && !is_test(b)) ? b : FUNCS_ALL[func_of(page)].pages[0]; ++s_rev; gone = 0; }
            } else gone = 0;
        }
        if (page == PAGE_TITLE && now - s_boot_us > 2500000) s_page = page = PAGE_KEYS, ++s_rev;
        if (page == PAGE_KEYS && now - s_boot_us > 32500000) s_page = page = PAGE_LINK, s_boot_link = true, ++s_rev;
        // Waveform: 8 fps. Others: on a new result, a change, or once a second.
        if (board::HAS_VIBRO && mag::AVAILABLE && func_of(page) == FUNC_PUMP) {   // the magnetometer goes along with every measurement
            mag::State ms = mag::state();
            guide::mag_feed(ms.found && ms.r.valid && !ms.r.zeroing && !ms.saturated, ms.r.field, ms.r.ac, ms.r.hz);
        }
        {   // coming back to the function from another one: a check that was done starts from the first question
            static int was = -1;
            if (board::HAS_VIBRO && page == PAGE_GUIDE && was != PAGE_GUIDE) guide::enter();
            was = page;
        }
        if (board::HAS_VIBRO && page != PAGE_GUIDE) guide::cancel();   // another screen: no countdown behind it
        bool due = standby ? now - last_draw > 5000000 || idle::tip_seq() != s_tip_seen : is_graph(page) ? now - last_draw > (s_gscale[page - PAGE_G_MAG] == 0 ? 125000 : 500000) : page == 2 ? now - last_draw > 125000 : page == PAGE_MAG_VIEW || page == PAGE_MAG_SOL ? now - last_draw > 100000 : page >= PAGE_TACHO ? now - last_draw > 250000 : now - last_draw > 1000000;
        if (meas::shown()) due = due || now - last_draw > 200000;
        if (!due && analysis::seq() == last_seq && s_rev == last_rev) continue;
        bool fresh = analysis::seq() != last_seq;
        last_seq = analysis::seq();
        last_rev = s_rev;
        last_draw = now;
        analysis::Result r = analysis::latest(page == 1);
        if (fresh && page == PAGE_VTEST) soundtest::feed(r);
        if (page == PAGE_GUIDE) {
            auto st = guide::state().step;
            if (st == guide::COUNT || st == guide::MEASURE) analysis::freeze(false);   // frozen figures are no measurement
            if (guide::tick(now, r, acq::status(acq::main_ch()).running, std::min<int>(c.averages, 8), c.shaft)) analysis::restart();   // every measurement is averaged from scratch
        }
        if (meas::shown() || meas::active()) {   // the browser's measurement (the device card): feed it from the sensor it asked for
            const bool was = meas::shown();
            meas::Input in;
            in.now_us = now, in.r = &r, in.need = std::min<int>(c.averages, 8), in.shaft = c.shaft;
            const bool run_ok = board::HAS_VIBRO && acq::status(acq::main_ch()).running && r.seq;
            if (run_ok) in.grav_ok = true, in.grav[0] = r.grav[0], in.grav[1] = r.grav[1], in.grav[2] = r.grav[2];
            switch (meas::state().sensor) {
            case meas::VIB:
                in.sensor_ok = run_ok;
                analysis::freeze(false);   // frozen figures are no measurement
                break;
            case meas::SND: {
                soundmeter::State sm = soundmeter::state();
                in.sensor_ok = sm.running;
                in.valid = sm.running && !sm.learning && !sm.waiting && sm.dba > 0;
                in.ch[0] = sm.dba, in.ch[1] = sm.cav, in.ch[2] = sm.bear, in.ch[3] = sm.imp;
                break;
            }
            case meas::RPM:
                if (tacho::AVAILABLE) {
                    in.sensor_ok = tacho::enabled() && !tacho_blocked();
                    tacho::State ts = tacho::state();
                    in.valid = in.sensor_ok && ts.steady && ts.rpm > 0;
                    in.ch[0] = ts.rpm, in.extra0 = float(ts.revs), in.extra1 = ts.spread, in.flag_a = ts.echo_now;
                }
                break;
            default:
                if (mag::AVAILABLE) {
                    mag::State ms = mag::state();
                    in.sensor_ok = ms.enabled && ms.found;
                    in.valid = in.sensor_ok && ms.r.valid && !ms.r.zeroing && !ms.saturated;
                    in.ch[0] = ms.r.field, in.ch[1] = ms.r.x, in.ch[2] = ms.r.y, in.ch[3] = ms.r.z, in.ch[4] = ms.r.ac, in.ch[5] = ms.r.hz;
                    in.flag_a = ms.r.ac_type, in.flag_b = ms.saturated;
                }
                break;
            }
            if (meas::tick(in)) analysis::restart();   // every measurement is averaged from scratch
            if (const uint32_t ms = s_manual_seq.load()) {   // one that the stick's own button started: kept when it is done
                const meas::State st = meas::state();
                if (st.seq != ms || st.step == meas::CANCELLED || st.step == meas::FAILED) s_manual_seq = 0;
                else if (st.step == meas::DONE) {
                    s_manual_seq = 0;
                    toast(records::save(st, st.sensor == meas::MAG && mag::zeroed()) ? L("Замер сохранён", "Measurement saved") : L("Нет места, замер не сохранён", "No room, not saved"));
                }
            }
            if (was != meas::shown()) ++s_rev;
        }
        render(r);
    }
}
}  // namespace

void page_step(int dir) {
    if (meas::shown()) { meas::dismiss(); ++s_rev; return; }   // a button leaves the browser's measurement
    if (tacho_blocked() || mag_stub()) return;   // a plug has no pages: the blue button does nothing, the top one changes the function
    if (is_test(s_page)) {   // a button leaves a test: back to where it was opened from
        int b = s_test_back;
        s_page = (b > 0 && !is_test(b)) ? b : FUNCS_ALL[func_of(s_page)].pages[0];
        ++s_rev;
        return;
    }
    int page = s_page, f = func_of(page);
    const Func &fn = FUNCS_ALL[f];
    int i = (index_in(f, page) + dir + fn.n) % fn.n;
    s_page = fn.pages[i];
    if (f != 4) s_boot_link = false;   // the QR codes are still about connecting the phone
    ++s_rev;
}

void func_step(int dir) {
    if (meas::shown()) { meas::dismiss(); ++s_rev; return; }
    if (bridge::mode()) return;
    int f = func_of(s_page);
    do f = FUNC_ORDER[(order_of(f) + dir + NFUNCS) % NFUNCS];
    while (!func_on(f));
    s_page = FUNCS_ALL[f].pages[0];   // always the top page of a function
    s_boot_link = false;
    ++s_rev;
}

void show_func(int f, bool from_web) {
    if (bridge::mode()) return;   // the Bridge mode holds the screen
    // The Bridge tab of the page shows the Bridge screens on the stick like any other tab shows its function (the buttons still
    // never lead there). Only the Bridge MODE (the button on the tab) stops the standby and the switching off.
    if (from_web && !board::CARDPUTER && board::HAS_VIBRO && f == 3) {
        s_page = PAGE_BRIDGE;
        s_boot_link = false;
        ++s_rev;
        return;
    }
    // The step-by-step measurement is the page's: the stick has no menu for it and shows the step the page is at (the buttons never lead here).
    if (from_web && !board::CARDPUTER && board::HAS_VIBRO && f == FUNC_PUMP) {
        s_page = PAGE_GUIDE;
        s_boot_link = false;
        ++s_rev;
        return;
    }
    if (f < 0 || f >= NFUNCS || !func_on(f)) return;
    s_page = FUNCS_ALL[f].pages[0];
    s_boot_link = false;
    ++s_rev;
}

static std::atomic<int> s_page_before{0};
void bridge_mode(bool on) {
    if (board::CARDPUTER) return;
    if (on == bridge::mode()) return;
    if (on) {
        s_page_before = s_page.load();
        bridge::set_mode(true);
        s_page = PAGE_BRIDGE;
    } else {
        bridge::set_mode(false);
        int back = s_page_before;
        s_page = (back == PAGE_BRIDGE || back == PAGE_SEA || back == PAGE_HULL) ? 0 : back;
    }
    s_boot_link = false;
    ++s_rev;
}

// Keys 1..n on the Cardputer: the n-th function the device has (the tachometer is absent there).
void show_func_key(int n) {
    for (int i = 0; i < NFUNCS; ++i)
        if (func_on(FUNC_ORDER[i]) && n-- == 0) { show_func(FUNC_ORDER[i]); return; }
}

int func() { return func_of(s_page); }
bool boot_link() { return s_boot_link; }
int pages_in_func() { return magpages::count(!mag_stub(), FUNCS_ALL[func_of(s_page)].n); }

// Long press of the big button on a Magnetometer page: the page's action (zero / reference / recording).
void mag_hold() {
    if (meas::shown()) return;
    if (!mag::AVAILABLE || func_of(s_page) != FUNC_MAG || mag_stub()) return;
    switch (s_page) {
    case PAGE_MAG_VIEW: break;   // the stick: a hold is a measurement (manual_measure), the zero is two clicks
    case PAGE_MAG_SOL: toast(mt(mag::ref_set_now() ? MT_TOAST_REF : MT_TOAST_NOREF)); break;
    case PAGE_MAG_REC: {
        bool was = mag::rec_running();
        bool on = mag::rec_toggle();
        toast(mt(on ? MT_TOAST_REC : was ? MT_TOAST_STOP : MT_TOAST_NOSEN));
        break;
    }
    default: break;
    }
    ++s_rev;
}

// ---- A measurement from the stick's own button ----
bool manual_measure() {
    if (board::CARDPUTER || !board::HAS_VIBRO || bridge::mode() || meas::shown() || meas::active()) return false;
    const int p = s_page, f = func_of(p);
    if (f != 0 && f != 1 && f != 2 && f != FUNC_MAG) return false;
    if (p != FUNCS_ALL[f].pages[0]) return false;
    if (guide::state().step == guide::COUNT || guide::state().step == guide::MEASURE) return false;
    if (f == 1 && tacho_blocked()) return false;
    if (f == FUNC_MAG && mag_stub()) return false;
    static const meas::Sensor SENS[] = {meas::VIB, meas::RPM, meas::SND, meas::SENSORS, meas::SENSORS, meas::SENSORS, meas::MAG};
    if (!meas::start(SENS[f], meas::K_UNIT, 0, 0, esp_timer_get_time())) return false;
    s_manual_seq = meas::state().seq;
    ++s_rev;
    return true;
}

bool mag_first_page() { return mag::AVAILABLE && !board::CARDPUTER && s_page == PAGE_MAG_VIEW && !mag_stub() && !meas::shown(); }

void mag_zero_now() {
    if (!mag_first_page()) return;
    mag::zero();
    toast(mt(MT_TOAST_ZERO));
    ++s_rev;
}

// Long press of the big button on a graph page: the next scale (now, 1, 3, 10 min). false = not a graph page.
bool graph_hold() {
    if (meas::shown()) return true;   // nothing to do behind the measurement screen
    int p = s_page;
    if (!is_graph(p)) return false;
    int g = p - PAGE_G_MAG;
    s_gscale[g] = (s_gscale[g] + 1) % g_nscales(g);
    s_g_until = 0;   // the new scale shows at once: the top line gives way to the scale, the foot to the line under the plot
    ++s_rev;
    return true;
}

// The blue button on the measurement screens. The Cardputer's keyboard drives the walk; on the stick the page does, and the button does nothing.
// true = used (the screen is drawn again); false = the first step is past its last choice.
bool guide_click() {
    if (!board::CARDPUTER) return true;
    return guide::click(esp_timer_get_time());
}

// A long press: takes the choice under the cursor (the Cardputer only).
void guide_hold() {
    if (!board::CARDPUTER) return;
    guide::hold(esp_timer_get_time());
}

void show_page(int page) {
    page = std::clamp(page, 0, PAGES - 1);
    if (bridge::mode() && page != PAGE_BRIDGE && page != PAGE_SEA && page != PAGE_HULL) return;   // a command from a phone does not leave the mode
    if (page == PAGE_TITLE) s_boot_us = esp_timer_get_time();
    if (page == PAGE_KEYS) s_boot_us = esp_timer_get_time() - 2500000;
    if (page == PAGE_TACHO && !tacho::AVAILABLE) return;
    if (!board::HAS_VIBRO && (page <= 2 || page == PAGE_AXES || page == PAGE_GUIDE || page == PAGE_HULL)) return;
    if (!board::CARDPUTER && !bridge::mode() && (page == PAGE_BRIDGE || page == PAGE_SEA || page == PAGE_HULL)) return;   // on the stick the Bridge screens only in the Bridge mode (the browser switches it on)
    if (page == 2 || (board::CARDPUTER && page == PAGE_VTEST)) return;   // 2: the old live wave is gone, the vibration graph shows it; the test: not on the Cardputer
    if (!mag::AVAILABLE && page >= PAGE_MAG_REC) return;
    if (!history::AVAILABLE && is_graph(page)) return;
    if (is_test(page) && !is_test(s_page)) s_test_back = s_page.load();
    s_page = page, s_boot_link = false;
    ++s_rev;
}

void snapshot(std::vector<uint8_t> &out, int &w, int &h) {
    std::lock_guard<std::mutex> fb(s_fb_mu);
    w = s_c.width();
    h = s_c.height();
    const uint8_t *p = static_cast<const uint8_t *>(s_c.getBuffer());
    if (!p) { w = h = 0; out.clear(); return; }
    out.assign(p, p + size_t(w) * h);
}

void snapshot_rows(const std::function<bool(const uint8_t *, int, int, int)> &fn) {
    std::lock_guard<std::mutex> fb(s_fb_mu);
    int w = s_c.width(), h = s_c.height();
    const uint8_t *p = static_cast<const uint8_t *>(s_c.getBuffer());
    if (!p) return;
    for (int y = 0; y < h; ++y)
        if (!fn(p + size_t(y) * w, w, h, y)) return;
}

void entry(const std::string &title, const std::string &value, const std::string &hint) {
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_entry = true;
        s_entry_title = title, s_entry_value = value, s_entry_hint = hint;
    }
    ++s_rev;
}

void entry_end() {
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_entry = false;
    }
    ++s_rev;
}

int page() { return s_page; }

// Start a job of the Network menu: with a "yes" first for the ports, and once for each network.
static void net_start(int act) {
    s_nact = act;
    s_nv = NV_RESULT;
    netscan::Summary sm = netscan::summary();
    const int job[] = {netscan::LINK, netscan::HOSTS, netscan::SUBNETS, netscan::PORTS};
    if (!netscan::request(job[act])) toast(sm.busy ? L("Занят, подождите", "Busy, wait") : L("Сначала выберите сеть", "Choose a network first"));
}
static void net_ask(int act) {
    netscan::Summary sm = netscan::summary();
    s_nact = act;
    if (act != NA_LINK && (act == NA_PORTS || s_nok != sm.ssid)) s_nv = NV_CONFIRM;
    else net_start(act);
}

void net_join(const std::string &ssid, const std::string &pass) {
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_njoin = ssid;
    }
    net::join(ssid, pass);
    s_page = PAGE_NET_WIFI;
    s_nv = NV_JOIN;
    s_boot_link = false;
    ++s_rev;
}

NetKey net_key(int k, std::string &ssid) {
    bool up = k == keyboard::UP || k == ';', down = k == keyboard::DOWN || k == '.', go = k == keyboard::ENTER || k == ' ',
         back = k == keyboard::ESC || k == keyboard::BACKSPACE || k == '`';
    if (!up && !down && !go && !back) return NetKey::NO;
    netscan::Summary sm = netscan::summary();
    int view = s_nv;
    ++s_rev;
    auto pick = [&]() {
        s_nv = NV_PICK;
        s_nsel = 0;
        if (!sm.busy) netscan::request(netscan::WIFI);
    };
    auto menu = [&](int sel) { s_nv = NV_MENU; s_nsel = sel; };
    switch (view) {
    case NV_MENU:
        if (back) break;
        if (!sm.joined) { if (go) pick(); break; }
        if (up) s_nsel = (s_nsel + NA_COUNT - 1) % NA_COUNT;
        if (down) s_nsel = (s_nsel + 1) % NA_COUNT;
        if (!go) break;
        if (s_nsel == NA_PICK) { pick(); break; }
        // A job already done, or running: its figure; Enter there starts it again, or stops it.
        if (s_nsel != NA_LINK && (net_result(sm, s_nsel) >= 0 || (sm.busy && !strcmp(sm.what, net_job(s_nsel))))) { s_nact = s_nsel.load(); s_nv = NV_RESULT; }
        else net_ask(s_nsel);
        break;
    case NV_PICK: {
        auto v = netscan::wifi_choices();
        int n = int(v.size());
        if (back) { menu(sm.joined ? int(NA_PICK) : 0); break; }
        if (!n) { if (go && !sm.busy) pick(); break; }
        s_nsel = std::clamp(s_nsel.load(), 0, n - 1);
        if (up) s_nsel = (s_nsel + n - 1) % n;
        if (down) s_nsel = (s_nsel + 1) % n;
        if (!go) break;
        const auto &c = v[s_nsel];
        if (c.eap) { toast(L("Нужен логин: не умею", "Needs a login: cannot")); break; }
        if (c.open) { net_join(c.ssid, ""); break; }
        for (auto &w : settings::wifi())
            if (w.ssid == c.ssid) { net_join(w.ssid, w.pass); return NetKey::USED; }
        ssid = c.ssid;
        return NetKey::PASSWORD;
    }
    case NV_JOIN: {
        net::Join j = net::join_state();
        if (j == net::Join::TRYING) { if (back) menu(0); break; }
        if (!go && !back) break;
        if (go && j == net::Join::BAD_PASS) {
            std::lock_guard<std::mutex> l(s_mu);
            ssid = s_njoin;
            return NetKey::PASSWORD;
        }
        if (j == net::Join::OK) menu(0);
        else pick();
        break;
    }
    case NV_CONFIRM:
        if (back) menu(s_nact);
        if (go) { s_nok = sm.ssid; net_start(s_nact); }
        break;
    default:
        if (back) menu(s_nact);
        if (!go) break;
        if (s_nact == NA_LINK) { if (sm.inet >= 0 || sm.mon) netscan::monitor(!sm.mon); }
        else if (sm.busy) netscan::stop();
        else net_ask(s_nact);
        break;
    }
    return NetKey::USED;
}

void toast(const std::string &t) {
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_toast = t;
        s_toast_until = esp_timer_get_time() + 1500000;
    }
    ++s_rev;
}

void init_canvas() {
    static bool done = false;
    if (done) return;
    done = true;
    s_w14.set(font_14, sizeof(font_14));
    s_w18.set(font_18, sizeof(font_18));
    s_w26.set(font_26, sizeof(font_26));
    s_w44.set(font_44, sizeof(font_44));
    F14.loadFont(&s_w14);
    F18.loadFont(&s_w18);
    F26.loadFont(&s_w26);
    F44.loadFont(&s_w44);
    s_c.setColorDepth(8);
    s_c.setPsram(false);   // 32 KB in internal RAM: smooth fonts read the canvas back, PSRAM made the stick 7x slower
    if (!s_c.createSprite(cfg::SCREEN_W, cfg::SCREEN_H)) ESP_LOGE(TAG, "No memory for the frame buffer");
}

void power_screen(const std::string &title, const std::string &line1, const std::string &line2, int level,
                  uint8_t brightness) {
    init_canvas();
    s_hold = true;
    {
        std::lock_guard<std::mutex> fb(s_fb_mu);
        s_c.fillScreen(BG);
        // Battery outline with the level inside.
        const int bx = 92, by = 10, bw = 50, bh = 24;
        s_c.drawRoundRect(bx, by, bw, bh, 4, MUTED);
        s_c.fillRect(bx + bw, by + 7, 3, 10, MUTED);
        int fill = std::clamp(level, 0, 100) * (bw - 6) / 100;
        s_c.fillRect(bx + 3, by + 3, std::max(level > 0 ? 2 : 0, fill), bh - 6, level < 15 ? BAD : ACCENT);
        text(title, 120, 42, &F26, level < 15 ? WARN : TEXT, textdatum_t::top_center);
        text(line1, 120, 80, &F18, MUTED, textdatum_t::top_center);
        text(line2, 120, 106, &F14, DIM, textdatum_t::top_center);
        std::lock_guard<std::recursive_mutex> l(bus::i2c);
        M5.Display.setRotation(landscape(settings::get().flip));
        M5.Display.setBrightness(brightness);
        s_c.pushSprite(0, 0);
    }
}

bool intro_key() {
    int p = s_page;
    if (p != PAGE_TITLE && p != PAGE_KEYS) return false;
    s_page = p == PAGE_TITLE ? PAGE_KEYS : PAGE_LINK;
    if (p == PAGE_KEYS) s_boot_link = true;
    if (p == PAGE_TITLE) s_boot_us = esp_timer_get_time() - 2500000;   // the hint's half minute starts now
    ++s_rev;
    return true;
}

void start() {
    init_canvas();
    s_boot_us = esp_timer_get_time();
    // Stack in internal RAM: faster. The Cardputer uses ~3.5 KB of it.
    if (xTaskCreatePinnedToCore(task, "ui", board::CARDPUTER ? 6656 : 8192, nullptr, 3, nullptr, 1) != pdPASS)
        ESP_LOGE(TAG, "No memory for the UI task");
}
}  // namespace ui
