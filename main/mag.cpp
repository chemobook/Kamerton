// Magnetometer driver: chip table, detection, sampling task, raw recording (see mag.h).
#include "mag.h"

#include <cstdio>
#include <cstring>

#if !defined(BOARD_CARDPUTER)
#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs.h>

#include <atomic>
#include <mutex>

#include "config.h"
#endif

namespace mag {

#if defined(BOARD_CARDPUTER)
void enable(bool) {}
bool enabled() { return false; }
State state() { return {}; }
void zero() {}
bool zeroed() { return false; }
void probe(bool) {}
bool plugged() { return false; }
float ref() { return 0; }
bool ref_set_now() { return false; }
void ref_clear() {}
bool rec_toggle() { return false; }
bool rec_running() { return false; }
std::string rec_csv_head() { return ""; }
int rec_csv_rows(std::string &, uint32_t &, int) { return 0; }
#else

namespace {
const char *TAG = "mag";

// ---------- the chips ----------
// A new chip is one more entry: where it sits, how to tell it (ID register), how to start it, where the
// status and the data are, how the data bytes read, and how many steps make a gauss.
struct RegVal { uint8_t reg, val; };
struct Chip {
    const char *name;
    uint8_t addr;
    uint8_t id_reg, id_len;
    uint8_t id[3];                    // expected bytes of the ID register(s)
    RegVal init[4];                   // written in order, reg 0 ends the list
    uint8_t status_reg, ready_bit;    // data ready
    uint8_t data_reg;                 // 6 bytes from here
    void (*decode)(const uint8_t b[6], int16_t raw[3]);
    float lsb_per_gs;
    int16_t sat_raw;                  // |raw| from here = over the range
    float range_gs;
};
void dec_le(const uint8_t b[6], int16_t r[3]) { for (int a = 0; a < 3; ++a) r[a] = int16_t(b[2 * a] | b[2 * a + 1] << 8); }
void dec_hmc(const uint8_t b[6], int16_t r[3]) {   // big endian, order X, Z, Y
    r[0] = int16_t(b[0] << 8 | b[1]);
    r[2] = int16_t(b[2] << 8 | b[3]);
    r[1] = int16_t(b[4] << 8 | b[5]);
}
const Chip CHIPS[] = {
    // QMC5883P: ID 0x80 in reg 0x00; reg 0x0B = 0x08 (+-8 G), reg 0x0A = 0xCF (ODR "200 Hz", continuous). Checked on the hardware: the chip really delivers about 260 Hz (its own
    // oscillator is not exact), so the rate is always taken from the sample times, never assumed.
    {"QMC5883P", 0x2C, 0x00, 1, {0x80}, {{0x0B, 0x08}, {0x0A, 0xCF}}, 0x09, 0, 0x01, dec_le, 3750.0f, 31000, 8.0f},
    // QMC5883L: ID 0xFF in reg 0x0D; reg 0x0B = 0x01, reg 0x09 = 0x1D (+-8 G, 200 Hz, continuous).
    {"QMC5883L", 0x0D, 0x0D, 1, {0xFF}, {{0x0B, 0x01}, {0x09, 0x1D}}, 0x06, 0, 0x00, dec_le, 3000.0f, 31000, 8.0f},
    // HMC5883L: "H43" in regs 0x0A..0x0C; reg 0x00 = 0x78 (8 averages, 75 Hz), reg 0x01 = 0x20 (+-1.3 G), reg 0x02 = 0 (continuous).
    // Only +-1.3 G and 75 Hz: it shows weak fields only, and no mains frequency.
    {"HMC5883L", 0x1E, 0x0A, 3, {'H', '4', '3'}, {{0x00, 0x78}, {0x01, 0x20}, {0x02, 0x00}}, 0x09, 0, 0x03, dec_hmc, 1090.0f, 2040, 1.3f},
};
constexpr int NCHIPS = sizeof(CHIPS) / sizeof(CHIPS[0]);

// ---------- shared state ----------
std::atomic<bool> s_want{false};
std::atomic<bool> s_rezero{false}, s_zeroed{false};
std::atomic<bool> s_probe{false}, s_plugged{false};   // see probe() in mag.h
#ifdef KMTN_MAG_BOOT_TEST
std::atomic<int> s_stack_free{-1}, s_sim{0};
#endif
bool s_task = false;
std::mutex s_mu;
State s_state;

// Raw recording: 12 bytes a sample, the buffer comes from PSRAM at the start and stays for the download.
struct RecSample { uint32_t t_ms; int16_t v[3]; };
std::mutex s_rec_mu;
RecSample *s_rec = nullptr;
std::atomic<uint32_t> s_rec_n{0};
std::atomic<bool> s_rec_on{false};
const Chip *s_rec_chip = nullptr;
float s_rec_rate = 0;

// ---------- reference, in its own NVS namespace (the user's settings are not touched) ----------
float s_ref = -1;   // -1: not read yet
float ref_load() {
    nvs_handle_t h;
    uint32_t u = 0;
    float v = 0;
    if (nvs_open("kmag", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u32(h, "ref", &u) == ESP_OK) std::memcpy(&v, &u, 4);
        nvs_close(h);
    }
    return v > 0 && v < 100 ? v : 0;
}
void ref_store(float v) {
    nvs_handle_t h;
    if (nvs_open("kmag", NVS_READWRITE, &h) != ESP_OK) return;
    uint32_t u;
    std::memcpy(&u, &v, 4);
    nvs_set_u32(h, "ref", u);
    nvs_commit(h);
    nvs_close(h);
}

bool read_reg(const m5::I2C_Class &b, uint8_t addr, uint8_t reg, uint8_t *out, size_t n, uint32_t hz) {
    return b.readRegister(addr, reg, out, n, hz);
}

// Looks for a chip from the table; the bus speed that worked stays.
const Chip *find_chip(const m5::I2C_Class &b, uint32_t &hz) {
    for (uint32_t f : {uint32_t(cfg::MAG_I2C_HZ), uint32_t(100000)}) {
        for (const Chip &c : CHIPS) {
            uint8_t id[3] = {0, 0, 0};
            if (!read_reg(b, c.addr, c.id_reg, id, c.id_len, f)) continue;
            if (std::memcmp(id, c.id, c.id_len) != 0) continue;
            hz = f;
            return &c;
        }
    }
    return nullptr;
}

bool start_chip(const m5::I2C_Class &b, const Chip &c, uint32_t hz) {
    for (const RegVal &rv : c.init) {
        if (!rv.reg) break;
        if (!b.writeRegister8(c.addr, rv.reg, rv.val, hz)) return false;
    }
    return true;
}

void publish(bool found, const Chip *c, const magcalc::Analyzer &an, bool sat) {
    std::lock_guard<std::mutex> l(s_mu);
    s_state.enabled = true;
    s_state.found = found;
    s_state.chip = c ? c->name : "";
    s_state.range_gs = c ? c->range_gs : 0;
    s_state.r = found ? an.result() : magcalc::Result();
    s_state.r.zeroing = found && an.zeroing();
    s_state.saturated = found && sat;
}

void task(void *) {
    m5::I2C_Class bus;
    bool up = false;
    const Chip *chip = nullptr;
    uint32_t hz = cfg::MAG_I2C_HZ;
    static magcalc::Analyzer an;   // 5 KB of buffers: not on the task's stack
    int64_t last_scan = 0, last_pub = 0, sat_until = 0, last_probe = 0;
    int fails = 0;
    while (true) {
        if (!s_want) {
            if (up) {
                bus.release();     // G1 and G2 are free again
                up = false;
                chip = nullptr;
                s_rec_on = false;
                std::lock_guard<std::mutex> l(s_mu);
                s_state = State();
            }
            if (s_probe) {   // only asking whether a chip is there: the bus is up for a moment, then free again
                const int64_t t = esp_timer_get_time();
                if (t - last_probe >= 1500000) {
                    last_probe = t;
                    bool found = false;
                    if (bus.begin(I2C_NUM_0, cfg::MAG_SDA, cfg::MAG_SCL)) {
                        uint32_t h = cfg::MAG_I2C_HZ;
                        found = find_chip(bus, h) != nullptr;
                        bus.release();
                    }
                    s_plugged = found;
                }
            } else {
                s_plugged = false;
                last_probe = 0;
            }
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        s_plugged = false;
        if (!up) {
            up = bus.begin(I2C_NUM_0, cfg::MAG_SDA, cfg::MAG_SCL);
            an.reset();
            chip = nullptr;
            if (!up) {
                ESP_LOGE(TAG, "I2C start failed");
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
        }
        int64_t now = esp_timer_get_time();
        if (s_rezero.exchange(false)) an.zero();
        if (!chip) {
            if (now - last_scan >= 1000000 || last_scan == 0) {
                last_scan = now;
                if (const Chip *c = find_chip(bus, hz); c && start_chip(bus, *c, hz)) {
                    chip = c;
                    fails = 0;
                    an.reset();
                    ESP_LOGI(TAG, "%s at 0x%02X, %u Hz bus", c->name, c->addr, unsigned(hz));
                }
                publish(chip != nullptr, chip, an, false);
            }
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        // A sample when the chip says one is ready; polled every 2 ms (the chip gives 200-260 a second, the rate is measured).
        uint8_t st = 0;
        if (!read_reg(bus, chip->addr, chip->status_reg, &st, 1, hz)) {
            if (++fails > 100) {        // the chip is gone: look for it again
                ESP_LOGW(TAG, "chip lost");
                chip = nullptr;
                last_scan = 0;
                publish(false, nullptr, an, false);
            }
            vTaskDelay(pdMS_TO_TICKS(2));
            continue;
        }
        if (st & (1 << chip->ready_bit)) {
            uint8_t d[6];
            if (read_reg(bus, chip->addr, chip->data_reg, d, 6, hz)) {
                fails = 0;
                int16_t raw[3];
                chip->decode(d, raw);
                now = esp_timer_get_time();
                bool over = false;
                for (int a = 0; a < 3; ++a)
                    if (raw[a] >= chip->sat_raw || raw[a] <= -chip->sat_raw) over = true;
                if (over) sat_until = now + 500000;
                float g[3] = {raw[0] / chip->lsb_per_gs, raw[1] / chip->lsb_per_gs, raw[2] / chip->lsb_per_gs};
                if (over && an.zeroing()) an.zero();   // a clipped sample would make a wrong zero point: start the second again
                an.push(g, now);
                if (s_rec_on) {
                    std::lock_guard<std::mutex> l(s_rec_mu);
                    uint32_t n = s_rec_n;
                    if (s_rec && n < uint32_t(cfg::MAG_REC_MAX)) {
                        s_rec[n] = {uint32_t(now / 1000), {raw[0], raw[1], raw[2]}};
                        s_rec_n = n + 1;
                    } else {
                        s_rec_on = false;   // full
                    }
                }
            } else {
                ++fails;
            }
        } else {
            vTaskDelay(pdMS_TO_TICKS(2));
        }
        if (now - last_pub > 50000) {
            last_pub = now;
            publish(true, chip, an, now < sat_until);
            std::lock_guard<std::mutex> l(s_mu);
            s_rec_rate = an.result().rate;
#ifdef KMTN_MAG_BOOT_TEST
            s_stack_free = int(uxTaskGetStackHighWaterMark(nullptr));
#endif
        }
    }
}
}  // namespace

void enable(bool on) {
    if (on && !s_task) {
        s_task = xTaskCreatePinnedToCore(task, "mag", 5120, nullptr, 4, nullptr, 1) == pdPASS;
        if (!s_task) ESP_LOGE(TAG, "No memory for the magnetometer task");
    }
    s_want = on;
}
bool enabled() { return s_want; }
void probe(bool on) {
    if (on && !s_task) {
        s_task = xTaskCreatePinnedToCore(task, "mag", 5120, nullptr, 4, nullptr, 1) == pdPASS;
        if (!s_task) ESP_LOGE(TAG, "No memory for the magnetometer task");
    }
    s_probe = on;
}
bool plugged() { return s_probe && s_plugged; }

State state() {
    State s;
    {
        std::lock_guard<std::mutex> l(s_mu);
        s = s_state;
    }
    s.enabled = s_want;
    s.ref = ref();
    s.recording = s_rec_on;
    s.rec_n = s_rec_n;
    s.rec_have = s_rec != nullptr && s_rec_n > 0;
    {
        std::lock_guard<std::mutex> l(s_rec_mu);
        uint32_t n = s_rec_n;
        if (s_rec && n > 1) s.rec_ms = s_rec[n - 1].t_ms - s_rec[0].t_ms;
    }
#ifdef KMTN_MAG_BOOT_TEST
    if (int n = s_sim; n > 0 && s.found) {
        s.r.zeroing = false, s.r.valid = true, s.saturated = n == 4;
        s.r.field = n == 1 || n == 2 ? 2.1f : n == 3 ? 1.2f : 8.0f;
        s.r.ac_type = n == 1, s.r.hz = n == 1 ? 50.0f : 0, s.r.ac = n == 1 ? 1.5f : 0.02f;
        s.r.x = s.r.field * 0.2f, s.r.y = -s.r.field * 0.9f, s.r.z = s.r.field * 0.1f;
        s.ref = n == 2 || n == 3 ? 2.1f : 0;
    }
#endif
    return s;
}

void zero() { s_rezero = true; s_zeroed = true; }
bool zeroed() { return s_zeroed; }

float ref() {
    if (s_ref < 0) s_ref = ref_load();
    return s_ref;
}
bool ref_set_now() {
    State s = state();
    if (!s.found || s.r.zeroing || s.r.field < cfg::MAG_NO_FIELD_GS) return false;
    s_ref = s.r.field;
    ref_store(s_ref);
    return true;
}
void ref_clear() {
    s_ref = 0;
    ref_store(0);
}

bool rec_toggle() {
    if (s_rec_on) {
        s_rec_on = false;
        return false;
    }
    State s = state();
    if (!s.found) return false;
    std::lock_guard<std::mutex> l(s_rec_mu);
    if (!s_rec) s_rec = static_cast<RecSample *>(heap_caps_malloc(sizeof(RecSample) * cfg::MAG_REC_MAX, MALLOC_CAP_SPIRAM));
    if (!s_rec) return false;
    s_rec_n = 0;
    for (const Chip &c : CHIPS)
        if (!std::strcmp(c.name, s.chip)) s_rec_chip = &c;
    s_rec_rate = s.r.rate;
    s_rec_on = true;
    return true;
}
bool rec_running() { return s_rec_on; }
#ifdef KMTN_MAG_BOOT_TEST
int test_stack_free() { return s_stack_free; }
void test_sim(int n) { s_sim = n; }
#endif

std::string rec_csv_head() {
    std::lock_guard<std::mutex> l(s_rec_mu);
    char b[200];
    snprintf(b, sizeof b, "# %s, %.1f Hz, %.0f LSB/gauss, raw values, zero point not removed\nt_s,x_raw,y_raw,z_raw,x_gs,y_gs,z_gs\n",
             s_rec_chip ? s_rec_chip->name : "?", s_rec_rate, s_rec_chip ? s_rec_chip->lsb_per_gs : 0.0f);
    return b;
}
int mag_csv_rows_unused();
int rec_csv_rows(std::string &out, uint32_t &next, int max_rows) {
    std::lock_guard<std::mutex> l(s_rec_mu);
    if (!s_rec || !s_rec_chip) return 0;
    uint32_t n = s_rec_n;
    int k = 0;
    char b[96];
    for (; next < n && k < max_rows; ++next, ++k) {
        const RecSample &s = s_rec[next];
        float l = s_rec_chip->lsb_per_gs;
        int len = snprintf(b, sizeof b, "%.3f,%d,%d,%d,%.4f,%.4f,%.4f\n", (s.t_ms - s_rec[0].t_ms) / 1000.0, s.v[0], s.v[1], s.v[2],
                           s.v[0] / l, s.v[1] / l, s.v[2] / l);
        out.append(b, size_t(len));
    }
    return k;
}
#endif
}  // namespace mag
