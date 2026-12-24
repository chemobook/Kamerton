#include "tacho.h"

#include <esp_log.h>
#include <esp_timer.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <vector>

#include "bus.h"
#include "tacho_sig.h"

#if !defined(BOARD_CARDPUTER)
#include <M5Unified.h>
#include <driver/gpio.h>
#include <driver/rmt_tx.h>
#endif

#if defined(BOARD_CARDPUTER)
// The Cardputer ADV has no IR receiver: no tachometer in its firmware at all.
namespace tacho {
void enable(bool) {}
bool enabled() { return false; }
State state(bool) { return {}; }
void reset() {}
void test_enable(bool) {}
Test test() { return {}; }
}  // namespace tacho
#else
namespace tacho {
namespace {
const char *TAG = "tacho";
std::atomic<bool> s_on{false};
std::mutex s_mu;

#if !defined(BOARD_CARDPUTER)
constexpr gpio_num_t PIN_TX = GPIO_NUM_46, PIN_RX = GPIO_NUM_42;
// Burst 20 carrier cycles, pause 30: short enough for ~770 looks a second, long enough for the
// receiver's gain control to keep answering.
constexpr uint32_t BURST_US = 526, PAUSE_US = 790;
constexpr int PERIODS = 64;

rmt_channel_handle_t s_tx = nullptr;
rmt_encoder_handle_t s_enc = nullptr;
bool s_hw = false;

// ISR side: the edge stream becomes revolution periods (tacho_sig.h: edge_period), the ring keeps the newest.
Edges s_e;
volatile uint32_t s_per[PERIODS];
volatile uint32_t s_n = 0;             // periods written (ring index = s_n % PERIODS)

void IRAM_ATTR on_edge(void *) {
    uint32_t p = edge_period(s_e, esp_timer_get_time());
    if (p) {
        s_per[s_n % PERIODS] = p;
        s_n = s_n + 1;
    }
}

bool hw_init() {
    if (s_hw) return true;
    rmt_tx_channel_config_t tc = {};
    tc.gpio_num = PIN_TX;
    tc.clk_src = RMT_CLK_SRC_DEFAULT;
    tc.resolution_hz = 1000000;
    tc.mem_block_symbols = 48;
    tc.trans_queue_depth = 2;
    if (rmt_new_tx_channel(&tc, &s_tx) != ESP_OK) { ESP_LOGE(TAG, "rmt tx"); return false; }
    rmt_carrier_config_t cc = {};
    cc.frequency_hz = 38000;
    cc.duty_cycle = 0.33f;
    rmt_apply_carrier(s_tx, &cc);
    rmt_copy_encoder_config_t ec = {};
    rmt_new_copy_encoder(&ec, &s_enc);
    gpio_config_t g = {};
    g.pin_bit_mask = 1ULL << PIN_RX;
    g.mode = GPIO_MODE_INPUT;
    g.pull_up_en = GPIO_PULLUP_ENABLE;
    g.intr_type = GPIO_INTR_NEGEDGE;                 // the receiver pulls low while it hears the carrier
    gpio_config(&g);
    esp_err_t e = gpio_install_isr_service(0);
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) { ESP_LOGE(TAG, "isr service"); return false; }
    gpio_isr_handler_add(PIN_RX, on_edge, nullptr);
    gpio_intr_disable(PIN_RX);
    s_hw = true;
    return true;
}

// 250 ms history, filled from the revolution periods by state().
float s_bins[HIST];
int64_t s_bin_t0 = 0;      // start time of the newest bin
double s_bin_sum = 0;
int s_bin_cnt = 0;
uint32_t s_seen = 0;       // periods already moved into bins
int s_revs = 0;
std::vector<uint32_t> s_win;   // the newest periods the signal check looks at (SIG_N)

void push_bin() {
    std::move(s_bins + 1, s_bins + HIST, s_bins);
    s_bins[HIST - 1] = s_bin_cnt ? float(s_bin_sum / s_bin_cnt) : 0.f;
    s_bin_sum = 0;
    s_bin_cnt = 0;
}
#endif
}  // namespace

void enable(bool on) {
#if !defined(BOARD_CARDPUTER)
    if (on == s_on) return;
    std::lock_guard<std::mutex> l(s_mu);
    if (on) {
        {
            std::lock_guard<std::recursive_mutex> b(bus::i2c);
            M5.Power.setExtOutput(true);             // the IR parts run from the 5 V rail
        }
        if (!hw_init()) return;
        rmt_enable(s_tx);
        rmt_symbol_word_t sym = {};
        sym.duration0 = BURST_US;
        sym.level0 = 1;
        sym.duration1 = PAUSE_US;
        sym.level1 = 0;
        rmt_transmit_config_t t = {};
        t.loop_count = -1;                           // repeat until switched off
        rmt_transmit(s_tx, s_enc, &sym, sizeof(sym), &t);
        s_e.last_start = 0;
        s_e.last_edge = 0;
        gpio_intr_enable(PIN_RX);
        s_on = true;
        ESP_LOGI(TAG, "on");
    } else {
        if (s_hw) {
            gpio_intr_disable(PIN_RX);
            rmt_disable(s_tx);
        }
        {
            std::lock_guard<std::recursive_mutex> b(bus::i2c);
            M5.Power.setExtOutput(false);            // the boost drains the battery (see main.cpp)
        }
        s_on = false;
        ESP_LOGI(TAG, "off");
    }
#else
    (void)on;
#endif
}

bool enabled() { return s_on; }

void reset() {
#if !defined(BOARD_CARDPUTER)
    std::lock_guard<std::mutex> l(s_mu);
    std::fill(s_bins, s_bins + HIST, 0.f);
    s_bin_t0 = 0;
    s_bin_sum = 0;
    s_bin_cnt = 0;
    s_seen = s_n;
    s_revs = 0;
    s_win.clear();
#endif
}

#if !defined(BOARD_CARDPUTER)
namespace {
bool s_test_on = false;
Test s_test;
uint32_t s_test_seen = 0;
std::vector<uint32_t> s_tp;   // pass intervals since the test started (last 200)
}  // namespace
#endif

void test_enable(bool on) {
#if !defined(BOARD_CARDPUTER)
    std::lock_guard<std::mutex> l(s_mu);
    if (on == s_test_on) return;
    s_test_on = on;
    s_test = Test();
    s_test_seen = s_n;
    s_tp.clear();
#else
    (void)on;
#endif
}

Test test() {
#if !defined(BOARD_CARDPUTER)
    std::lock_guard<std::mutex> l(s_mu);
    if (!s_test_on || s_test.phase == T_DONE) return s_test;
    uint32_t n = s_n;
    if (n - s_test_seen > PERIODS) s_test_seen = n - PERIODS;
    for (; s_test_seen != n; ++s_test_seen) s_tp.push_back(uint32_t(s_per[s_test_seen % PERIODS]));
    if (s_tp.size() > 200) s_tp.erase(s_tp.begin(), s_tp.end() - 200);
    // Walk back from the newest interval while short and long ones alternate (ratio ~1:2).
    int m = int(s_tp.size()), run = 0;
    for (int i = m - 1; i > 0; --i) {
        float r = float(s_tp[i]) / float(s_tp[i - 1]);
        if ((r > 0.4f && r < 0.62f) || (r > 1.6f && r < 2.5f)) ++run;
        else break;
    }
    int pairs = (run + 1) / 2;
    if (pairs < 3) {
        if (s_test.phase == T_RUN && m && esp_timer_get_time() - s_e.last_start > 3000000) s_test = Test();   // disk stopped
        return s_test;
    }
    s_test.phase = T_RUN;
    s_test.revs = pairs;
    double ang = 0, lo = 1e18, hi = 0, sum = 0;
    int cnt = 0;
    for (int i = m - 2 * pairs; i + 1 < m; i += 2) {
        double a = s_tp[i], b = s_tp[i + 1], rev = a + b;
        ang += 360.0 * std::min(a, b) / rev;
        double rpm = 60e6 / rev;
        lo = std::min(lo, rpm), hi = std::max(hi, rpm), sum += rpm;
        ++cnt;
    }
    if (!cnt) return s_test;
    s_test.angle = float(ang / cnt);
    s_test.rpm = float(sum / cnt);
    s_test.spread = float((hi - lo) / (sum / cnt) * 100.0);
    if (pairs >= TEST_REVS) {
        s_test.angle_ok = std::fabs(s_test.angle - TEST_ANGLE) <= 5.f;
        s_test.steady_ok = s_test.spread <= 5.f;
        s_test.passed = s_test.angle_ok && s_test.steady_ok;
        s_test.phase = T_DONE;
        ESP_LOGI(TAG, "test: angle %.1f, %.0f rpm, spread %.1f%%", s_test.angle, s_test.rpm, s_test.spread);
    }
    return s_test;
#else
    return Test();
#endif
}

State state(bool with_hist) {
    State st;
#if !defined(BOARD_CARDPUTER)
    std::lock_guard<std::mutex> l(s_mu);
    int64_t now = esp_timer_get_time();
    if (!s_bin_t0) s_bin_t0 = now;
    uint32_t n = s_n;
    if (n - s_seen > PERIODS) s_seen = n - PERIODS;
    // New periods go into the current bin; whole bins that passed are pushed first.
    // A period counts (graph, mean, revolutions) only while the last SIG_N of them agree: see tacho_sig.h.
    for (; s_seen != n; ++s_seen) {
        const uint32_t p = s_per[s_seen % PERIODS];
        s_win.push_back(p);
        if (s_win.size() > size_t(SIG_N)) s_win.erase(s_win.begin());
        float r = 0;
        if (steady(s_win.data(), int(s_win.size()), &r)) {
            s_bin_sum += r;
            ++s_bin_cnt;
            ++s_revs;
        }
    }
    while (now - s_bin_t0 >= BIN_MS * 1000) {
        push_bin();
        s_bin_t0 += BIN_MS * 1000;
        if (now - s_bin_t0 > 2000000) s_bin_t0 = now;   // screen was off: don't spin through
    }
    // Now: the median of the last periods, only while they agree and the mark passed lately (2.5 periods, 2 s at least).
    float rpm_now = 0;
    uint32_t med = 0;
    if (steady(s_win.data(), int(s_win.size()), &rpm_now, &med) && now - int64_t(s_e.last_start) < std::max<int64_t>(2000000, int64_t(med) * 5 / 2)) {
        st.rpm = rpm_now;
        st.steady = true;
    }
    st.bins.assign(s_bins + HIST - BINS, s_bins + HIST);
    if (with_hist) st.hist.assign(s_bins, s_bins + HIST);
    double sum = 0;
    int cnt = 0;
    float lo = 1e9f, hi = 0;
    for (float b : st.bins)
        if (b > 0) { sum += b; ++cnt; lo = std::min(lo, b); hi = std::max(hi, b); }
    if (cnt) { st.avg = float(sum / cnt); st.spread = hi - lo; }
    st.revs = s_revs;
    st.echoes = s_e.echoes;
    st.echo_now = s_e.last_edge && now - s_e.last_edge < 200000;
#endif
    return st;
}
}  // namespace tacho
#endif
