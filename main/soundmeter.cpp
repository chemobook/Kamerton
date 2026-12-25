#include "soundmeter.h"

#include <M5Unified.h>
#include <driver/gpio.h>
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

#include "analysis.h"
#include "board.h"
#include "bus.h"
#include "dsp.h"
#include "fine_ring.h"
#include "gain_logic.h"
#include "web.h"

namespace soundmeter {
namespace {
const char *TAG = "sound";

constexpr int RATE = 16000;
// Block size: 1024 points = 64 ms, 15.6 Hz per line. The stick always works so. The Cardputer (no PSRAM) takes 1024 as well
// while at most one page is watching and the heap has room (see pick_n()), and falls back to 512 (32 ms, 31 Hz) otherwise.
constexpr int NMAX = 1024, N_SMALL = 512;
constexpr size_t BIG_KEEP_FREE = 56 * 1024;   // the Cardputer takes 1024 only if this much internal heap is left after its buffers and the microphone driver
int N = board::HAS_PSRAM ? NMAX : N_SMALL;     // the block size now; changes only while the microphone is off
int H = N / 2;
// Full-scale sine (0 dBFS) to dB SPL, a rough figure: the ES8311 runs at 0 dB gain on both boards, and a
// quiet room reads about 30 dB(A), a laptop speaker at half volume about 70 dB(A) at 30 cm.
constexpr float SPL_OFFSET = board::HAS_PSRAM ? 132.f : 108.f;   // rough: the Cardputer runs +24 dB of amplifier gain
constexpr float QUIET_DBA = 42.f;       // below this the bars are not shown

std::atomic<bool> s_on{false};
std::mutex s_mu;
State s_state;
bool s_task = false;

// Work buffers, one allocation each (the biggest is 4 KB: the Cardputer's heap is fragmented). The stick takes them once and keeps
// them (the sample blocks and the FFT in PSRAM, the small arrays in internal memory, as they were when they were static); the
// Cardputer takes them when the screen opens and gives them back when it closes, so that they cost nothing the rest of the time.
int16_t *s_raw = nullptr;                  // the block process() works on
int16_t *s_rawb[2] = {nullptr, nullptr};   // the two blocks the microphone fills in turn
float *s_re = nullptr, *s_im = nullptr;
float *s_spec = nullptr, *s_bg = nullptr;  // the background is summed in s_bg while it is learnt
struct Tables {
    float *win = nullptr, *aw_noeq = nullptr, *eqk = nullptr;   // Hann window (first half: it is symmetric), A-weighting / lift, lift
} T;
constexpr int FQ_MAX = 16;
int FQ = FQ_MAX;             // frames kept for the reader (the Cardputer's 1024 mode keeps fewer: memory)
float *s_prevp = nullptr;    // line power (before the background is taken out) of the previous frame
float *s_pA = nullptr, *s_pB = nullptr;   // this block's frame and the half-shifted one before it
int16_t *s_praw = nullptr;   // the previous block's samples
uint8_t *s_ft2 = nullptr;    // the frames of this block, 2 x (H - 1) bytes
uint8_t *s_fq = nullptr;     // the ring of frames, FQ rows of H - 1 bytes (lines 1..H-1 at 0..H-2): a row is exactly `lines`, as fine_copy() steps
void *s_mem[16];
int s_nmem = 0;
bool s_mem_ready = false;

void *take(size_t bytes, bool psram) {
    uint32_t caps = psram && board::HAS_PSRAM ? MALLOC_CAP_SPIRAM : (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    void *p = s_nmem < 16 ? heap_caps_malloc(bytes, caps) : nullptr;
    if (p) memset(p, 0, bytes), s_mem[s_nmem++] = p;
    return p;
}
void free_all() {
    for (int i = 0; i < s_nmem; ++i) heap_caps_free(s_mem[i]);
    s_nmem = 0, s_mem_ready = false;
    s_re = s_im = s_spec = s_bg = s_prevp = s_pA = s_pB = nullptr;
    s_raw = s_rawb[0] = s_rawb[1] = nullptr, s_praw = nullptr, s_ft2 = s_fq = nullptr;
    T = Tables();
}
// Takes the buffers for blocks of n points.
bool alloc_for(int n) {
    if (board::HAS_PSRAM && s_mem_ready) return true;   // the stick keeps its buffers
    free_all();
    N = n, H = n / 2;
    FQ = !board::HAS_PSRAM && n >= NMAX ? 8 : FQ_MAX;
    const size_t fl = sizeof(float);
    s_re = static_cast<float *>(take(N * fl, true)), s_im = static_cast<float *>(take(N * fl, true));
    s_spec = static_cast<float *>(take(H * fl, true)), s_bg = static_cast<float *>(take(H * fl, true));
    s_rawb[0] = static_cast<int16_t *>(take(N * 2, true)), s_rawb[1] = static_cast<int16_t *>(take(N * 2, true));
    s_raw = s_rawb[0];
    T.win = static_cast<float *>(take(H * fl, true)), T.aw_noeq = static_cast<float *>(take(H * fl, true)), T.eqk = static_cast<float *>(take(H * fl, true));
    s_prevp = static_cast<float *>(take(H * fl, false)), s_pA = static_cast<float *>(take(H * fl, false)), s_pB = static_cast<float *>(take(H * fl, false));
    s_praw = static_cast<int16_t *>(take(N * 2, false));
    s_ft2 = static_cast<uint8_t *>(take(2 * (H - 1), false)), s_fq = static_cast<uint8_t *>(take(size_t(FQ) * (H - 1), false));
    if (!(s_re && s_im && s_spec && s_bg && s_rawb[0] && s_rawb[1] && T.win && T.aw_noeq && T.eqk && s_prevp && s_pA && s_pB && s_praw && s_ft2 && s_fq)) {
        free_all();
        return false;
    }
    s_mem_ready = true;
    return true;
}

bool make_tables();   // below, after the functions it uses

// Which block size to run now. The Cardputer's 1024 costs ~14 KB of heap more than 512 while the screen is open, which a second
// page watching at the same time does not leave (it had 44 KB at the lowest with 512): then 512, and from a running 1024 too.
int pick_n() {
    if (board::HAS_PSRAM) return NMAX;
    return web::clients() >= 2 ? N_SMALL : NMAX;
}

bool get_bufs() {
    int n = pick_n();
    if (!alloc_for(n)) {
        if (n == N_SMALL || !alloc_for(N_SMALL)) return false;
    } else if (!board::HAS_PSRAM && n == NMAX && heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < BIG_KEEP_FREE) {
        ESP_LOGW(TAG, "heap left %u after the 1024 buffers: below %u, working with 512", unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)), unsigned(BIG_KEEP_FREE));
        if (!alloc_for(N_SMALL)) return false;
    }
    if (!make_tables()) return false;
    return true;
}
void drop_bufs() {
    if (board::HAS_PSRAM) return;
    free_all();
}
// Fine spectrum for the page (see soundmeter.h)
std::atomic<int64_t> s_fine_until{0};
// How long process() takes, by parts (EMA, us), for /api/state: measuring beats guessing.
std::atomic<int> s_us_wait{0}, s_us_period{0};   // the loop: waiting for the microphone per block, and start-to-start of two blocks
std::atomic<int> s_us_total{0}, s_us_fft{0}, s_us_fine{0}, s_us_bands{0}, s_us_max{0};
uint32_t s_heap0 = 0, s_heap_bufs = 0, s_heap_mic = 0;   // guarded by s_mu
std::atomic<uint32_t> s_n_blocks{0}, s_n_frames{0}, s_n_late{0};
inline void ema(std::atomic<int> &a, int64_t v) { a = int(a.load() + (v - a.load()) / 8); }
std::atomic<int> s_fine_fps{10};
float s_bacc = 0;            // the share of blocks that also give the half-shifted frame
// Two frames per block: the block's own window and one shifted by half a block (50 % overlap), ~30 a second.
bool s_have_praw = false;
int64_t s_ft[FQ_MAX];        // when each frame is centred (us)
uint32_t s_fq_n = 0;         // frames written so far
uint32_t s_fq_base = 0;      // the frames before this were made with another block size: the reader skips them
int s_learn_n = 0;
constexpr int64_t BG_WAIT_US = 2000000;
constexpr int BG_SECONDS = 3;
std::atomic<int64_t> s_wait_until{0};   // when the background recording starts, 0 = none asked
std::atomic<int> s_bg_cmd{0};           // 1 start learning, 2 forget
bool s_have_bg = false;
int s_learning = 0;                     // blocks left to learn

// ---- microphone gain (ES8311 register 0x14, low nibble: analog gain, 3 dB a step, 0..10) and overload
constexpr uint8_t ES_ADDR = 0x18, ES_PGA_REG = 0x14;
constexpr int PGA_MAX = gain::MAX;
int s_pga = 0, s_pga_ref = 0;           // now, and the setting the level offset was worked out at
std::atomic<bool> s_hold{false};        // a measurement runs: the gain stays as it is until its result
std::atomic<int> s_gain_cmd{-1};        // manual setting from the browser (index), -1 = automatic
int s_quiet_blocks = 0, s_over_hold = 0, s_probe = 0, s_settle = 0;
bool s_reseed = false;                  // the smoothed spectrum starts again from the next block
float s_peak_db = -120.f;
bool s_over = false, s_too_loud = false;
constexpr int OVER_HOLD_BLOCKS = 20;    // ~2 s: the warning stays after the last clipped block
constexpr int PROBE_BLOCKS = 15;        // ~1.5 s of listening when the screen opens, before the level is trusted

void set_pga(int idx) {
    idx = std::clamp(idx, 0, PGA_MAX);
    std::lock_guard<std::recursive_mutex> l(bus::i2c);
    uint8_t r = M5.In_I2C.readRegister8(ES_ADDR, ES_PGA_REG, 400000);
    M5.In_I2C.writeRegister8(ES_ADDR, ES_PGA_REG, uint8_t((r & 0xF0) | idx), 400000);
    ESP_LOGI(TAG, "mic gain %d dB (reg 0x14 was 0x%02X)", idx * 3, r);
    s_pga = idx;
    s_reseed = true;
    s_settle = 2;   // the first blocks after a step are not trusted
}

// Overload from the signal itself: converter rails, or a flat top (the microphone clips before the converter):
// at least 8 samples in a row within 4 steps of the block's extreme, and the extreme above a quarter of full scale.
bool overloaded(const int16_t *x, int n, int &peak) {
    int mx = -32768, mn = 32767, rail = 0;
    for (int i = 0; i < n; ++i) {
        mx = std::max<int>(mx, x[i]), mn = std::min<int>(mn, x[i]);
        if (x[i] >= 32700 || x[i] <= -32700) ++rail;
    }
    peak = std::max(mx, -mn);
    if (rail >= 2) return true;
    if (peak < 8000) return false;
    int run_hi = 0, run_lo = 0;
    for (int i = 0; i < n; ++i) {
        run_hi = x[i] >= mx - 4 ? run_hi + 1 : 0;
        run_lo = x[i] <= mn + 4 ? run_lo + 1 : 0;
        if ((run_hi >= 8 && mx > 8000) || (run_lo >= 8 && mn < -8000)) return true;
    }
    return false;
}

// Band edges as FFT lines: 50 Hz .. 8 kHz on a log scale, every band at least one line wide.
struct Edges {
    int e[NBANDS + 1];
    Edges() {
        for (int i = 0; i <= NBANDS; ++i) {
            float hz = 50.f * std::pow(8000.f / 50.f, float(i) / NBANDS);
            int k = int(std::lround(hz * N / RATE));
            e[i] = i == 0 ? std::max(1, k) : std::max(e[i - 1] + 1, k);
            if (e[i] > H) e[i] = H;
        }
        e[NBANDS] = H;
    }
};
Edges s_ed;   // made again with the block size in make_tables()
const Edges &edges() { return s_ed; }

float clamp01(float v) { return std::min(1.f, std::max(0.f, v)); }
float cav_of(float flat) { return clamp01((flat - 0.25f) / 0.45f); }
float bear_of(float hf_db) { return clamp01((hf_db + 30.f) / 20.f); }
float imp_of(float kurt) { return clamp01((kurt - 4.f) / 8.f); }

// ---- test with the bot's file
constexpr float SEG_S = 5.f, MARK_MIN_S = 1.5f;
std::atomic<bool> s_test_on{false}, s_active{false};
Test s_test;
int64_t s_mark_since = 0, s_t0 = 0;
struct Acc { double p = 0, flat = 0, hf = 0, kurt = 0; int n = 0; } s_acc[6];

void test_reset_locked() {
    s_hold = false;
    s_test = Test();
    s_mark_since = 0;
    for (auto &a : s_acc) a = Acc();
}

void test_finish_locked() {
    auto lvl = [](const Acc &a) { return a.n ? 10.f * std::log10(float(a.p / a.n) + 1e-14f) : -140.f; };
    auto avg = [](const Acc &a, double Acc::*f) { return a.n ? float(a.*f / a.n) : 0.f; };
    for (int i = 0; i < 6; ++i)
        ESP_LOGI(TAG, "test seg %d: %.1f dB, flat %.2f, hf %.1f, kurt %.1f, n %d", i, lvl(s_acc[i]), avg(s_acc[i], &Acc::flat),
                 avg(s_acc[i], &Acc::hf), avg(s_acc[i], &Acc::kurt), s_acc[i].n);
    Test &t = s_test;
    t.val[0] = lvl(s_acc[1]) - lvl(s_acc[0]);
    t.ok[0] = t.val[0] >= 15.f;
    // Phone and laptop speakers colour white noise a lot: it must only read clearly broader
    // than the 1-4 kHz band noise.
    float f_noise = avg(s_acc[1], &Acc::flat), f_band = avg(s_acc[4], &Acc::flat);
    t.val[1] = cav_of(f_noise);
    t.ok[1] = f_noise >= 0.1f && f_noise >= 2.f * f_band;
    // 3-8 kHz noise must read as high-frequency, and clearly more so than the 1-4 kHz noise.
    float hf_hf = avg(s_acc[2], &Acc::hf), hf_mid = avg(s_acc[4], &Acc::hf);
    t.val[2] = bear_of(hf_hf);
    t.ok[2] = t.val[2] >= 0.6f && hf_hf - hf_mid >= 2.f;
    ESP_LOGI(TAG, "test hf share: %.1f dB (3-8k), %.1f dB (1-4k)", hf_hf, hf_mid);
    float i_click = imp_of(avg(s_acc[3], &Acc::kurt)), i_noise = imp_of(avg(s_acc[1], &Acc::kurt));
    t.val[3] = i_click;
    t.ok[3] = i_click >= 0.4f && i_click > i_noise + 0.3f;
    t.val[4] = lvl(s_acc[5]) - lvl(s_acc[4]);
    t.ok[4] = std::fabs(t.val[4] - 12.f) <= 4.f;
    t.passed = true;
    for (bool o : t.ok) t.passed = t.passed && o;
    t.phase = T_DONE;
    s_hold = false;
    ESP_LOGI(TAG, "test: %.1f dB, cav %.2f, bear %.2f, imp %.2f, step %.1f dB -> %d", t.val[0], t.val[1], t.val[2], t.val[3],
             t.val[4], t.passed);
}

// One block: mean square in the band, flatness, HF share, kurtosis; `mark`: a 2 kHz tone dominates.
void test_feed(float ms, float flat, float hf_db, float kurt, bool mark) {
    if (!s_test_on) return;
    int64_t now = esp_timer_get_time();
    std::lock_guard<std::mutex> l(s_mu);
    Test &t = s_test;
    if (t.phase == T_DONE) return;
    if (t.phase == T_WAIT) {
        if (mark) {
            if (!s_mark_since) s_mark_since = now;
        } else {
            if (s_mark_since && (now - s_mark_since) / 1e6f >= MARK_MIN_S) {
                test_reset_locked();
                t.phase = T_RUN;
                s_hold = true;   // the level step of the test must not meet a changed gain
                s_t0 = now;
                ESP_LOGI(TAG, "test marker heard");
            }
            s_mark_since = 0;
        }
        return;
    }
    float ts = (now - s_t0) / 1e6f;
    int seg = int(ts / SEG_S);
    if (seg >= 6) { test_finish_locked(); return; }
    t.segment = seg;
    float in = ts - seg * SEG_S;
    if (in < 1.f || in > SEG_S - 0.5f) return;   // edges: the speaker and the timing settle
    Acc &a = s_acc[seg];
    a.p += ms, a.flat += flat, a.hf += hf_db, a.kurt += kurt, ++a.n;
}

// A-weighting (IEC 61672), as a power factor.
float a_weight2(float f) {
    if (f <= 0) return 0;
    double f2 = double(f) * f;
    double ra = (12194.0 * 12194.0 * f2 * f2) /
                ((f2 + 20.6 * 20.6) * std::sqrt((f2 + 107.7 * 107.7) * (f2 + 737.9 * 737.9)) * (f2 + 12194.0 * 12194.0));
    double a = ra * 1.2589;   // +2.0 dB: 0 dB at 1 kHz
    return float(a * a);
}

// The Cardputer's microphone sits behind a port in the case and hears the top octaves some
// 9 dB weaker than the stick's (measured with the same noise): lift it ~4 dB an octave above 1 kHz
// for the shape figures (cavitation, bearings); the level in dB(A) is taken without the lift.
inline float eq(int k) {
    if (board::HAS_PSRAM) return 1.f;
    float f = float(k) * RATE / N;
    return f > 1000.f ? std::pow(f / 1000.f, 1.33f) : 1.f;
}

bool make_tables() {
    static int built_n = 0;   // the stick builds them once; the Cardputer after every allocation
    if (board::HAS_PSRAM && built_n == N) return true;
    if (!T.win || !T.aw_noeq || !T.eqk) return false;
    for (int i = 0; i < H; ++i) T.win[i] = 0.5f - 0.5f * std::cos(2 * float(M_PI) * i / (N - 1));
    for (int k = 0; k < H; ++k) {
        T.eqk[k] = eq(k);
        T.aw_noeq[k] = a_weight2(float(k) * RATE / N) / T.eqk[k];
    }
    s_ed = Edges();
    dsp::fft_prepare(N);
    built_n = N;
    return true;
}

void reset_bufs() {
    std::fill(s_spec, s_spec + H, 0.f);
    s_have_bg = false;
    s_learning = 0;
    s_have_praw = false, s_bacc = 0;   // no previous block: the first frame has nothing to share a window with
    std::fill(s_prevp, s_prevp + H, 0.f);
    s_fq_base = s_fq_n;
}

bool mic(bool on) {
    std::lock_guard<std::recursive_mutex> l(bus::i2c);
    if (!on) {
        M5.Mic.end();
        return true;
    }
    auto c = M5.Mic.config();
    c.sample_rate = RATE;
    c.magnification = 1;        // raw samples: levels are worked out here
    c.noise_filter_level = 0;
    c.over_sampling = 1;
    if (!board::HAS_PSRAM) c.dma_buf_count = 4, c.left_channel = true;   // less memory; the slot it was measured on
    // The stick lost ~8 ms (one DMA descriptor) of sound between blocks (14 blocks a second instead of 15.6; the Cardputer has
    // none): the capture task (priority 2, any core) was kept off the processor by the other tasks. Above the sound task (4) it
    // gives 15.5 blocks and 31 frames a second, nothing lost (measured on the stick, 2026-12-25).
    if (board::HAS_PSRAM) c.task_priority = 6;
    M5.Mic.config(c);
    if (!M5.Mic.begin()) return false;
    // Cardputer ADV: M5.begin() leaves the codec's data line (GPIO46) an output, and the I2S
    // driver of ESP-IDF 5.5 only turns its input on: the ESP would read its own pin
    // (espressif/esp-idf#18621). Switch the output driver off; the I2S input stays routed.
    if (!board::HAS_PSRAM) gpio_set_direction(GPIO_NUM_46, GPIO_MODE_INPUT);
    // The Cardputer's codec starts with the microphone amplifier at its minimum: the room
    // would be a few steps of the converter. +24 dB still leaves an engine room unclipped.
    if (!board::HAS_PSRAM) M5.In_I2C.writeRegister8(0x18, 0x14, 0x18, 400000);
    // The stick's codec is set to +32 dB digital gain by M5Unified: an engine room would clip.
    M5.In_I2C.writeRegister8(0x18, 0x17, 0xBF, 400000);   // ES8311 ADC volume 0 dB
    // The level offset below belongs to the gain the codec has now (the stick: whatever M5Unified left, logged;
    // the Cardputer: the +24 dB set above). Every step away from it is taken out of the dB figures.
    s_pga_ref = M5.In_I2C.readRegister8(ES_ADDR, ES_PGA_REG, 400000) & 0x0F;
    s_pga = s_pga_ref;
    ESP_LOGI(TAG, "mic gain at start: %d dB (index %d)", s_pga * 3, s_pga);
    s_quiet_blocks = 0, s_over_hold = 0, s_probe = PROBE_BLOCKS, s_settle = 0, s_over = s_too_loud = false;
    s_peak_db = -120.f;
    return true;
}

// Gain: automatic unless the browser holds a value. Never changes while a background is being recorded or is set:
// that background belongs to this gain.
void gain_step(bool over) {
    gain::Ctl c{s_pga, s_pga_ref, s_quiet_blocks};
    int manual = s_gain_cmd;
    bool bg_fixed = s_have_bg || s_learning || s_wait_until;
    // A manual value on top of a background: that background no longer fits this gain.
    if (manual >= 0 && bg_fixed && !s_hold && std::min(manual, s_pga_ref) != s_pga) s_bg_cmd = 2, s_wait_until = 0, bg_fixed = false;
    int want = gain::next(c, over, s_peak_db, bg_fixed || s_hold, manual);
    s_quiet_blocks = c.quiet_blocks;
    if (want != s_pga) set_pga(want);
}

inline float win(int i) { return T.win[i < H ? i : N - 1 - i]; }   // the Hann window is symmetric: only its first half is kept

void process() {
    const int64_t t_start = esp_timer_get_time();
    int64_t t_fft = 0, t_fine = 0, t_bands = 0;
    {
        int peak = 0;
        bool over = overloaded(s_raw, N, peak);
        s_peak_db = 20.f * std::log10(std::max(peak, 1) / 32768.f);
        if (s_settle > 0) --s_settle;   // after a gain step: no verdict yet
        else {
            if (over) s_over_hold = OVER_HOLD_BLOCKS;
            else if (s_over_hold) --s_over_hold;
            gain_step(over);
        }
        if (s_probe > 0) --s_probe;
        s_over = s_over_hold > 0;
        s_too_loud = s_over && s_pga == 0;   // clips at the lowest gain: nothing left to lower
    }
    // Mean, then a time-domain impact measure: kurtosis of the first difference (a high-pass).
    int32_t isum = 0;
    for (int i = 0; i < N; ++i) isum += s_raw[i];
    const float mean = float(isum) / N;
    // The differences are scaled to full scale = 1, so that d^4 and its sum fit a float (the ESP32-S3 has no double hardware).
    float m2 = 0, m4 = 0;
    for (int i = 1; i < N; ++i) {
        float d = float(int(s_raw[i]) - int(s_raw[i - 1])) * (1.f / 32768.f), d2 = d * d;
        m2 += d2, m4 += d2 * d2;
    }
    m2 /= (N - 1), m4 /= (N - 1);
    float kurt = m2 > 1e-9f * (1.f / 1073741824.f) ? m4 / (m2 * m2) : 3.f;
    const bool want_fine = esp_timer_get_time() < s_fine_until;
    bool use_b = false;
    if (want_fine && s_have_praw) {   // 15 frames a second need no second window; 30 need it in every block
        s_bacc += std::clamp((s_fine_fps.load() - 15) / 15.f, 0.f, 1.f);
        if (s_bacc >= 1.f) s_bacc -= 1.f, use_b = true;
    }
    if (use_b) {   // the window shifted by half a block: the second half of the last block and the first of this
        for (int i = 0; i < N; ++i) {
            int16_t v = i < N / 2 ? s_praw[N / 2 + i] : s_raw[i - N / 2];
            s_re[i] = (float(v) - mean) * (1.f / 32768.f) * win(i);
            s_im[i] = 0;
        }
        int64_t f0 = esp_timer_get_time();
        dsp::fft(s_re, s_im, N);
        t_fft += esp_timer_get_time() - f0;
        const float nf = 2.f / (float(N) * (3.f * N / 8.f));
        for (int k = 1; k < H; ++k) s_pB[k] = (s_re[k] * s_re[k] + s_im[k] * s_im[k]) * nf * T.eqk[k];
    }
    for (int i = 0; i < N; ++i) {
        s_re[i] = (float(s_raw[i]) - mean) * (1.f / 32768.f) * win(i);
        s_im[i] = 0;
    }
    {
        int64_t f0 = esp_timer_get_time();
        dsp::fft(s_re, s_im, N);
        t_fft += esp_timer_get_time() - f0;
    }
    // Power per line, scaled so that the sum is the mean square (Hann: sum w^2 = 3N/8).
    const float norm = 2.f / (float(N) * (3.f * N / 8.f));
    int cmd = s_bg_cmd.exchange(0);
    if (cmd) s_have_bg = false, s_learning = 0;
    // The click of the button and the hand leaving it must not get into the background.
    if (int64_t w = s_wait_until; w && esp_timer_get_time() >= w) {
        s_wait_until = 0;
        s_learning = BG_SECONDS * RATE / N, s_learn_n = 0, std::fill(s_bg, s_bg + H, 0.f);
    }
    for (int k = 1; k < H; ++k) {
        float p = (s_re[k] * s_re[k] + s_im[k] * s_im[k]) * norm * T.eqk[k];
        if (s_reseed) s_spec[k] = p;
        else s_spec[k] += (N >= 1024 ? 0.25f : 0.13f) * (p - s_spec[k]);   // ~0.4 s smoothing
        if (s_learning) s_bg[k] += p;
    }
    if (s_learning) {
        ++s_learn_n;
        if (--s_learning == 0) {
            for (int k = 0; k < H; ++k) s_bg[k] /= s_learn_n;
            s_have_bg = true;
        }
    }
    // The spectrum with the background taken out (what is left of each line, never below zero).
    auto net = [&](int k) { return s_have_bg ? std::max(0.f, s_spec[k] - 1.1f * s_bg[k]) : s_spec[k]; };
    auto bin = [](float hz) { return std::clamp(int(hz * N / RATE), 1, H - 1); };
    float pa = 0, ptot = 0, phf = 0, lsum = 0, asum = 0;
    int b1 = bin(1000), b2 = bin(7000), b3 = bin(3000), b4 = bin(7900), b0 = bin(100);
    for (int k = 1; k < H; ++k) {
        float p = net(k);
        pa += p * T.aw_noeq[k];   // the level as heard: no lift
        if (k >= b0 && k <= b4) ptot += p;
        if (k >= b3 && k <= b4) phf += p;
        if (k >= b1 && k <= b2) lsum += std::log(p + 1e-14f), asum += p;
    }
    s_reseed = false;
    int nb = b2 - b1 + 1;
    // Raw block figures for the test: no background, no smoothing.
    {
        float r_tot = 0, r_hf = 0, r_ls = 0, r_as = 0, r_mark = 0, r_all = 0;
        int m1 = bin(1900), m2 = bin(2100);
        for (int k = 1; k < H; ++k) {
            float p = (s_re[k] * s_re[k] + s_im[k] * s_im[k]) * norm * T.eqk[k];
            if (k >= b0 && k <= b4) r_tot += p, r_all += p;
            if (k >= b3 && k <= b4) r_hf += p;
            if (k >= b1 && k <= b2) r_ls += std::log(p + 1e-14f), r_as += p;
            if (k >= m1 && k <= m2) r_mark += p;
        }
        float r_flat = r_as > 0 ? float(std::exp(float(r_ls) / nb) / (r_as / nb)) : 0.f;
        float r_hfdb = r_tot > 0 ? 10.f * std::log10(float(r_hf / r_tot) + 1e-9f) : -60.f;
        bool mark = r_all > 1e-9f && r_mark > 0.7f * r_all;
        test_feed(float(r_tot), r_flat, r_hfdb, kurt, mark);
    }
    // The fine spectrum for the page: each frame averaged with the one before it, the background out, dB x 2 in a byte.
    int nfr = 0;
    const int64_t t_f0 = esp_timer_get_time();
    if (want_fine) {
        for (int k = 1; k < H; ++k) s_pA[k] = (s_re[k] * s_re[k] + s_im[k] * s_im[k]) * norm * T.eqk[k];
        auto frame = [&](uint8_t *o, const float *cur, const float *prev) {
            for (int k = 1; k < H; ++k) {
                float pn = 0.5f * (cur[k] + prev[k]);
                if (s_have_bg) pn = std::max(0.f, pn - 1.1f * s_bg[k]);
                float db = 10.f * std::log10(pn * float(H) + 1e-14f) + 3.01f + SPL_OFFSET;
                o[k - 1] = uint8_t(std::lround(std::clamp(db, 0.f, 127.f) * 2));
            }
        };
        const bool had_b = use_b;
        if (had_b) frame(s_ft2 + size_t(nfr++) * (H - 1), s_pB, s_prevp);
        frame(s_ft2 + size_t(nfr++) * (H - 1), s_pA, had_b ? s_pB : s_prevp);
        std::copy(s_pA + 1, s_pA + H, s_prevp + 1);
    }
    t_fine = esp_timer_get_time() - t_f0;
    std::copy(s_raw, s_raw + N, s_praw);
    s_have_praw = true;
    const int64_t t_b0 = esp_timer_get_time();
    float bands[NBANDS];   // dB per band: the mean power of its lines times the line count of the whole range (white noise reads flat)
    for (int b = 0; b < NBANDS; ++b) {
        float sum = 0;
        int k0 = edges().e[b], k1 = std::max(k0 + 1, edges().e[b + 1]);
        for (int k = k0; k < k1 && k < H; ++k) sum += net(k);
        float p = float(sum / (k1 - k0)) * H;
        bands[b] = std::max(0.f, 10.f * std::log10(p + 1e-14f) + 3.01f + SPL_OFFSET - 3.f * (s_pga - s_pga_ref));
    }
    t_bands = esp_timer_get_time() - t_b0;
    float dba = 10.f * std::log10(float(pa) + 1e-14f) + 3.01f + SPL_OFFSET - 3.f * (s_pga - s_pga_ref);   // +3 dB: re a full-scale sine
    float flat = asum > 0 ? float(std::exp(lsum / nb) / (asum / nb)) : 0.f;        // 1 = white noise
    float hf_db = ptot > 0 ? 10.f * std::log10(float(phf / ptot) + 1e-9f) : -60.f;
    std::lock_guard<std::mutex> l(s_mu);
    State &s = s_state;
    s.running = true;
    s.fft_n = N;
    s.dba = s.dba <= 0 ? dba : s.dba + 0.3f * (dba - s.dba);
    s.quiet = s.dba < QUIET_DBA;
    float gate = clamp01((s.dba - QUIET_DBA) / 6.f);
    s.cav += 0.2f * (gate * cav_of(flat) - s.cav);
    s.bear += 0.2f * (gate * bear_of(hf_db) - s.bear);
    float imp = gate * imp_of(kurt);
    s.imp = std::max(imp, s.imp * 0.9f);   // a knock shows at once and fades in about a second
    s.bg = s_have_bg;
    s.over = s_over, s.too_loud = s_too_loud, s.peak_db = s_peak_db;
    s.gain_db = 3 * s_pga, s.gain_max_db = 3 * s_pga_ref, s.gain_auto = s_gain_cmd < 0, s.probing = s_probe > 0;
    std::copy(bands, bands + NBANDS, s.band);
    if (nfr) {
        int64_t tend = esp_timer_get_time(), blk = int64_t(N) * 1000000 / RATE;
        for (int i = 0; i < nfr; ++i) {
            memcpy(s_fq + size_t(s_fq_n % FQ) * (H - 1), s_ft2 + size_t(i) * (H - 1), H - 1);
            s_ft[s_fq_n % FQ] = tend - (nfr - i) * blk / 2;   // B at the start of the block, A at its middle
            ++s_fq_n;
        }
    }
    s.learning = s_learning > 0;
    int64_t w = s_wait_until;
    s.waiting = w ? std::max(1, int((w - esp_timer_get_time() + 999999) / 1000000)) : 0;
    const int64_t total = esp_timer_get_time() - t_start;
    ema(s_us_total, total), ema(s_us_fft, t_fft), ema(s_us_fine, t_fine), ema(s_us_bands, t_bands);
    if (total > s_us_max) s_us_max = int(total);
    ++s_n_blocks, s_n_frames += nfr;
    if (total > int64_t(N) * 1000000 / RATE) ++s_n_late;
}

// The microphone and the buffers go; the readers of the fine spectrum are told first, under the lock, so that none is left holding them.
void stop_run() {
    {
        std::lock_guard<std::mutex> l(s_mu);
        s_state.running = false, s_state.learning = false, s_state.waiting = 0;
    }
    mic(false);
    drop_bufs();
    s_active = false;
    s_wait_until = 0, s_learning = 0;   // left the screen: no recording when it comes back
}

void task(void *) {
    bool running = false;
    int np = 0;   // the block that was queued first, the next to be worked on
    int64_t t_idle = 0, t_prev = 0;   // end of the last block's work, start of its work
    while (true) {
        if (!s_on) {
            if (running) {
                stop_run();
                running = false;
            }
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (!running) {
            if (!board::HAS_PSRAM && !analysis::released()) {   // wait until the vibration analysis has stopped
                vTaskDelay(pdMS_TO_TICKS(50));
                continue;
            }
            const uint32_t h0 = uint32_t(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            if (!get_bufs()) {
                ESP_LOGE(TAG, "No memory for the sound level meter");
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            reset_bufs();
            const uint32_t h1 = uint32_t(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            if (!mic(true)) {
                ESP_LOGE(TAG, "Microphone did not start");
                drop_bufs();
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            {
                std::lock_guard<std::mutex> l(s_mu);
                s_heap0 = h0, s_heap_bufs = h1, s_heap_mic = uint32_t(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            }
            ESP_LOGI(TAG, "internal heap: %u at open, %u after buffers, %u after the microphone driver", unsigned(h0), unsigned(h1), unsigned(s_heap_mic));
            running = true;
            s_active = true;
            std::fill(s_spec, s_spec + H, 0.f);
            M5.Mic.record(s_rawb[0], N, RATE);   // the first block after start is a click: dropped
            while (M5.Mic.isRecording()) vTaskDelay(1);
            // Two blocks are queued at all times: while one is worked on the other is being recorded, so the microphone never
            // stops between blocks (it did, for the work and a tick: 14 blocks a second instead of 15.6, and the half-shifted
            // frame of a block did not join its neighbour).
            np = 0, t_idle = t_prev = 0;
            M5.Mic.record(s_rawb[0], N, RATE);
            M5.Mic.record(s_rawb[1], N, RATE);
        }
        if (N >= NMAX && !board::HAS_PSRAM && web::clients() >= 2) {   // a second page came: the 1024 mode gives its memory back, 512 starts again
            ESP_LOGI(TAG, "second page: 1024 -> 512");
            stop_run();
            running = false;
            continue;
        }
        if (M5.Mic.isRecording() >= 2) {   // both slots busy: the older block is not finished yet
            vTaskDelay(1);
            continue;
        }
        const int64_t t_go = esp_timer_get_time();
        if (t_idle) ema(s_us_wait, t_go - t_idle);
        if (t_prev) ema(s_us_period, t_go - t_prev);
        t_prev = t_go;
        s_raw = s_rawb[np];
        process();   // a pause on the vibration meter is not a pause here
        for (int tries = 0; !M5.Mic.record(s_rawb[np], N, RATE) && tries < 100; ++tries) vTaskDelay(1);   // queue it again
        np ^= 1;
        t_idle = esp_timer_get_time();
    }
}
}  // namespace

void start() {
    if (!s_task) s_task = xTaskCreatePinnedToCoreWithCaps(task, "sound", board::HAS_PSRAM ? 8192 : 5120, nullptr, 4, nullptr, 1, board::big_caps()) == pdPASS;
    if (!s_task) ESP_LOGE(TAG, "No memory for the sound task");
}

float band_pos(float hz) {
    const Edges &ed = edges();
    float k = hz * N / RATE;
    for (int b = 0; b < NBANDS; ++b)
        if (k < ed.e[b + 1]) return b + std::clamp((k - ed.e[b]) / float(std::max(1, ed.e[b + 1] - ed.e[b])), 0.f, 1.f);
    return NBANDS;
}

void enable(bool on) {
    if (on) start();
    s_on = on;
}

bool enabled() { return s_on; }
bool active() { return s_active || s_on; }

void fine_rate(int fps) { s_fine_fps = std::clamp(fps, 10, 30); }

void fine_want() { s_fine_until = esp_timer_get_time() + 2000000; }

int fine_lines() { return H - 1; }

int fine_pending(uint32_t seq) {
    std::lock_guard<std::mutex> l(s_mu);
    if (!s_state.running) return 0;
    if (int32_t(s_fq_base - seq) > 0) seq = s_fq_base;   // frames of an earlier run (another block size) are not offered
    uint32_t n = s_fq_n - seq;
    return int(std::min<uint32_t>(n, FQ));
}

int fine(uint8_t *out, uint32_t &seq, int &h, int max_frames, int lines) {
    std::lock_guard<std::mutex> l(s_mu);
    if (!s_state.running || lines != H - 1) return 0;   // the block size changed since the caller sized its buffer: next time
    if (int32_t(s_fq_base - seq) > 0) seq = s_fq_base;
    h = H;
    return fine_copy(out, s_fq, s_ft, FQ, H - 1, s_fq_n, seq, max_frames, esp_timer_get_time());
}

State state() {
    State s;
    {
        std::lock_guard<std::mutex> l(s_mu);
        s = s_state;
    }
    s.heap0 = s_heap0, s.heap_bufs = s_heap_bufs, s.heap_mic = s_heap_mic;
    s.wait_us = s_us_wait, s.period_us = s_us_period;
    s.proc_us = s_us_total, s.proc_fft_us = s_us_fft, s.proc_fine_us = s_us_fine, s.proc_bands_us = s_us_bands, s.proc_max_us = s_us_max;
    s.blocks = s_n_blocks, s.frames = s_n_frames, s.late = s_n_late;
    return s;
}

void test_enable(bool on) {
    if (on == s_test_on) return;
    std::lock_guard<std::mutex> l(s_mu);
    test_reset_locked();
    s_test_on = on;
}

Test test() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_test;
}

void hold_gain(bool on) { s_hold = on; }

void set_gain(int db) {   // browser: -1 = automatic, else 0..max in dB (rounded to 3 dB)
    s_gain_cmd = db < 0 ? -1 : std::clamp((db + 1) / 3, 0, PGA_MAX);
}

bool background_toggle() {
    bool had;
    {
        std::lock_guard<std::mutex> l(s_mu);
        had = s_state.bg || s_state.learning || s_state.waiting;
        s_state.bg = s_state.learning = false;
        s_state.waiting = had ? 0 : int(BG_WAIT_US / 1000000);
    }
    s_wait_until = had ? 0 : esp_timer_get_time() + BG_WAIT_US;
    s_bg_cmd = had ? 2 : 1;
    return !had;
}

void background_hold() {
    if (s_wait_until) s_wait_until = esp_timer_get_time() + BG_WAIT_US;
}
}  // namespace soundmeter
