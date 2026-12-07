#include "ui.h"

#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <vector>

#include "acq.h"
#include "analysis.h"
#include "bus.h"
#include "config.h"
#include "fonts/font_14.h"
#include "fonts/font_18.h"
#include "fonts/font_26.h"
#include "fonts/font_44.h"
#include "net.h"
#include "safe_boot.h"
#include "settings.h"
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
constexpr int PAGES = 4;

M5Canvas s_c(&M5.Display);
lgfx::PointerWrapper s_w14, s_w18, s_w26, s_w44;
lgfx::VLWfont F14, F18, F26, F44;

std::atomic<int> s_page{0};
std::atomic<uint32_t> s_rev{1};
std::mutex s_mu;
std::string s_toast;
int64_t s_toast_until = 0;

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

// Sensor tag: ВСТР internal, ВНЕШ external, 2Д both (external on the
// bearing + internal as the foundation reference). "!" = the external sensor
// was chosen but is not answering, so the internal one measures.
void sensor_tag(int x, int y) {
    uint8_t mode = settings::get().sensor;
    bool ext_ok = acq::main_ch() == acq::CH_EXT;
    const char *t = mode == SENSOR_BMI270 ? "ВСТР" : !ext_ok ? "ВСТР!" : mode == SENSOR_BOTH ? (acq::dual() ? "2Д" : "ВНЕШ") : "ВНЕШ";
    text(t, x, y, &F14, mode != SENSOR_BMI270 && !ext_ok ? WARN : DIM);
}

void status_bar(const char *title) {
    text(title, 4, 2, &F14, MUTED);
    sensor_tag(4 + s_c.textWidth(title, &F14) + 8, 2);
    int b = bus::battery;
    std::string bs = b < 0 ? "" : (bus::charging ? "+" : "") + std::to_string(b) + "%";
    text(bs, 236, 2, &F14, b >= 0 && b < 15 ? BAD : MUTED, textdatum_t::top_right);
    if (analysis::frozen()) text("ПАУЗА", 132, 2, &F14, WARN, textdatum_t::top_center);
    else if (web::clients() > 0) text("телефон", 132, 2, &F14, ACCENT, textdatum_t::top_center);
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

void page_overview(const acq::Status &st, const analysis::Result &r) {
    status_bar("Обзор");
    if (!st.running) {
        text("Датчик", 120, 40, &F18, MUTED, textdatum_t::top_center);
        text(st.error.empty() ? "запуск…" : st.error, 120, 66, &F18, WARN, textdatum_t::top_center);
        return;
    }
    if (!r.seq) {
        text("Набираю данные…", 120, 56, &F18, MUTED, textdatum_t::top_center);
        return;
    }
    // Zone badge
    uint32_t zc = ZONE_COL[r.zone];
    s_c.fillRoundRect(4, 22, 44, 50, 8, zc);
    text(analysis::zone_name(r.zone), 26, 32, &F26, BG, textdatum_t::top_center);
    // Headline velocity
    text(vfmt(r.v_rms), 56, 20, &F44, TEXT);
    text("мм/с RMS", 236, 26, &F14, MUTED, textdatum_t::top_right);
    text(std::string("ось ") + AXIS_NAME[r.worst], 236, 44, &F14, AXIS_COL[r.worst], textdatum_t::top_right);
    for (int a = 0; a < 3; ++a) {
        float frac = std::min(1.0f, r.axis[a].v_rms_mms / std::max(0.1f, settings::get().zone_cd * 1.5f));
        s_c.fillRect(4 + a * 15, 75, 13, 3, DIM);
        s_c.fillRect(4 + a * 15, 75, std::max(1, int(13 * frac)), 3, AXIS_COL[a]);
    }
    // Running speed: big, with where it comes from.
    const auto &mo = r.mo;
    int x = 4;
    if (mo.rpm_hz > 0) {
        std::string rpm = fmt("%.0f", mo.rpm_hz * 60);
        text(rpm, x, 80, &F26, TEXT);
        x += s_c.textWidth(rpm.c_str(), &F26) + 5;
    } else {
        text("—", x, 80, &F26, DIM);
        x += s_c.textWidth("—", &F26) + 5;
    }
    text("об/мин", x, 90, &F14, MUTED);
    x += s_c.textWidth("об/мин", &F14) + 6;
    bool sure = mo.rpm_src == machine::RPM_MANUAL || (mo.rpm_src == machine::RPM_AUTO && mo.rpm_conf >= 0.4f);
    const char *src = mo.rpm_src == machine::RPM_MANUAL ? "ручн." : sure ? "авто" : "?";
    text(src, x, 90, &F14, sure ? ACCENT : WARN);
    // Right of the speed: background / coherence state.
    if (r.bg_sub) text("фон вычтен", 236, 90, &F14, ACCENT, textdatum_t::top_right);
    else if (r.dual) text("подавл. 2Д", 236, 90, &F14, ACCENT, textdatum_t::top_right);
    else if (mo.mains_hz > 0) text(fmt("сеть %.0f", mo.mains_hz), 236, 90, &F14, DIM, textdatum_t::top_right);
    // Bottom line: what matters most, as much as fits.
    const auto &m = r.axis[r.worst];
    uint8_t mode = settings::get().sensor;
    if (mode != SENSOR_BMI270 && r.main_ch != acq::CH_EXT) {
        text("внешний датчик не найден", 4, 114, &F14, WARN);
        return;
    }
    std::vector<std::string> parts;
    if (std::fabs(mo.v_pump[r.worst] - r.v_rms) > 0.01f) parts.push_back("насос " + vfmt(mo.v_pump[r.worst]));
    if (mo.peak_hz > 0) parts.push_back("пик " + fmt("%.1f Гц", mo.peak_hz));
    parts.push_back("эксц " + fmt("%.1f", m.kurtosis));
    parts.push_back("ВЧ " + fmt("%.3f g", m.hf_rms_g));
    text(fit(parts, 232, &F14), 4, 114, &F14, m.kurtosis > 5 ? WARN : MUTED);
}

void page_spectrum(const analysis::Result &r) {
    status_bar("Спектр");
    if (!r.seq || r.spectrum[0].empty()) {
        text("Нет данных", 120, 56, &F18, MUTED, textdatum_t::top_center);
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
        text(fmt("%.1f Гц", r.mo.peak_hz) + "  " + vfmt(r.mo.peak_v) + " мм/с", 236, 22, &F14, TEXT, textdatum_t::top_right);
    text("0", x0, 118, &F14, MUTED);
    text(fmt("%.0f Гц", fmax), 236, 118, &F14, MUTED, textdatum_t::top_right);
    text(std::string("ось ") + AXIS_NAME[r.worst], 120, 118, &F14, AXIS_COL[r.worst], textdatum_t::top_center);
}

void page_wave(const acq::Status &st) {
    status_bar("Сигнал");
    if (!st.running) {
        text(st.error.empty() ? "датчик не запущен" : st.error, 120, 56, &F18, WARN, textdatum_t::top_center);
        return;
    }
    const int w = 232, n = w;                      // one sample per pixel: ~145 ms at 1600 Hz
    static float buf[n * 3];
    int ch = acq::main_ch();
    uint64_t head = acq::head(ch);
    if (head < uint64_t(n) || !acq::copy(ch, head - n, n, buf, acq::session(ch))) return;
    float mean[3] = {}, span = 0.02f;
    for (int a = 0; a < 3; ++a) {
        for (int i = 0; i < n; ++i) mean[a] += buf[i * 3 + a];
        mean[a] /= n;
        for (int i = 0; i < n; ++i) span = std::max(span, std::fabs(buf[i * 3 + a] - mean[a]));
    }
    const int y0 = 24, lane = 34;
    for (int a = 0; a < 3; ++a) {
        int cy = y0 + lane * a + lane / 2;
        s_c.drawFastHLine(4, cy, w, SURF);
        int prev = cy;
        for (int i = 0; i < n; ++i) {
            int y = cy - int((buf[i * 3 + a] - mean[a]) / span * (lane / 2 - 1));
            if (i) s_c.drawLine(4 + i - 1, prev, 4 + i, y, AXIS_COL[a]);
            prev = y;
        }
        text(AXIS_NAME[a], 4, cy - lane / 2 + 1, &F14, AXIS_COL[a]);
    }
    text(fmt("±%.3f g", span), 236, 2 + 18, &F14, MUTED, textdatum_t::top_right);
}

void page_net(const acq::Status &st) {
    status_bar("Сеть");
    // Own network first: on a ship it is the only way in.
    text("Сеть " SETUP_AP_SSID, 4, 22, &F18, ACCENT);
    text("192.168.4.1", 4, 42, &F26, TEXT);
    text(settings::ap_pass().empty() ? "без пароля" : "с паролем", 236, 50, &F14, MUTED, textdatum_t::top_right);
    if (net::connected())
        text(fit({net::ip(), net::rssi() ? std::to_string(net::rssi()) + " дБм" : "", "Wi-Fi " + net::ssid()}, 232, &F14), 4, 76,
             &F14, MUTED);
    else if (settings::sta())
        text("Wi-Fi: ищу знакомую сеть…", 4, 76, &F14, DIM);
    text("Телефонов: " + std::to_string(web::clients()), 4, 96, &F14, MUTED);
    text(std::string("v") + VIBRO_VERSION + (safe_boot::safe_mode() ? "  БЕЗОПАСНЫЙ РЕЖИМ" : ""), 4, 114, &F14,
         safe_boot::safe_mode() ? WARN : DIM);
    if (st.running) text(st.info.name, 236, 114, &F14, DIM, textdatum_t::top_right);
}

void render(const analysis::Result &r) {
    acq::Status st = acq::status(acq::main_ch());
    s_c.fillScreen(BG);
    switch (s_page.load()) {
    case 0: page_overview(st, r); break;
    case 1: page_spectrum(r); break;
    case 2: page_wave(st); break;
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
    int64_t last_draw = 0;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(50));
        Config c = settings::get();
        uint8_t want_rot = c.flip ? 3 : 1;
        if (want_rot != rot) { rot = want_rot; M5.Display.setRotation(rot); last_rev = 0; }
        uint8_t want_bright = uint8_t(c.brightness * 51);
        if (want_bright != bright) {
            bright = want_bright;
            std::lock_guard<std::recursive_mutex> l(bus::i2c);   // backlight may sit on the power chip
            M5.Display.setBrightness(bright);
        }
        int64_t now = esp_timer_get_time();
        int page = s_page;
        // Waveform: 8 fps. Others: on a new result, a change, or once a second.
        bool due = page == 2 ? now - last_draw > 125000 : now - last_draw > 1000000;
        if (!due && analysis::seq() == last_seq && s_rev == last_rev) continue;
        last_seq = analysis::seq();
        last_rev = s_rev;
        last_draw = now;
        render(analysis::latest(page == 1));
    }
}
}  // namespace

void page_step(int dir) {
    s_page = (s_page + dir + PAGES) % PAGES;
    ++s_rev;
#if CONFIG_HEAP_POISONING_COMPREHENSIVE
    ESP_LOGI("ui", "page %d", int(s_page));
#endif
}

void toast(const std::string &t) {
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_toast = t;
        s_toast_until = esp_timer_get_time() + 1500000;
    }
    ++s_rev;
}

void start() {
    s_w14.set(font_14, sizeof(font_14));
    s_w18.set(font_18, sizeof(font_18));
    s_w26.set(font_26, sizeof(font_26));
    s_w44.set(font_44, sizeof(font_44));
    F14.loadFont(&s_w14);
    F18.loadFont(&s_w18);
    F26.loadFont(&s_w26);
    F44.loadFont(&s_w44);
    s_c.setColorDepth(8);
    s_c.setPsram(true);
    if (!s_c.createSprite(cfg::SCREEN_W, cfg::SCREEN_H)) ESP_LOGE(TAG, "No memory for the frame buffer");
    if (xTaskCreatePinnedToCoreWithCaps(task, "ui", 8192, nullptr, 3, nullptr, 1, MALLOC_CAP_SPIRAM) != pdPASS)
        ESP_LOGE(TAG, "No memory for the UI task");
}
}  // namespace ui
