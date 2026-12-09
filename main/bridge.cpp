#include "bridge.h"

#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <initializer_list>
#include <atomic>
#include <mutex>
#include <utility>

#include "acq.h"
#include "board.h"
#include "settings.h"

namespace bridge {
namespace {
const char *TAG = "bridge";
constexpr float HZ = 4.f;              // motion samples a second (block means of the sensor)
constexpr int HIST = 512;              // 128 s of history: roll periods up to ~30 s
constexpr int LOG_N = 144;             // 24 h at one entry per 10 min
constexpr int64_t LOG_EVERY_US = 600LL * 1000000;
constexpr float SLAM_G = 0.3f;         // a quarter-second mean this far from 1 g: a slam
constexpr float RAD = float(M_PI) / 180.f;

std::mutex s_mu;
State s_state;
Ship s_ship;
uint32_t s_ship_rev = ~0u;
LogEntry *s_log = nullptr;
int s_log_n = 0;
// The stick keeps the bridge running all the time. The Cardputer (no PSRAM) only while the bridge
// screens are open: its 10 KB would starve the analysis and the sound meter.
std::atomic<bool> s_want{!board::CARDPUTER};
std::atomic<int64_t> s_want_since{0};
// Requests to the task: 1 tie to the ship, 2 untie, 3 level calibration, 4 turn step 1, 5 turn step 2.
int s_req = 0;
float s_req_heel = 0, s_req_trim = 0;   // the ship's true heel and trim at that moment (clinometer, draughts)
float s_turn_h = 0, s_turn_t = 0;       // step 1 of the 180° turn: raw heel and trim
bool s_turn1 = false;

// History, scaled: roll and pitch 0.01 deg, vertical acceleration 0.1 mg.
int16_t *s_roll = nullptr, *s_pitch = nullptr, *s_az = nullptr;
int s_head = 0, s_count = 0;
int64_t s_slam_t[64];                  // times of the last slams
int s_slam_head = 0;

double jnum(cJSON *o, const char *k) {
    cJSON *v = cJSON_GetObjectItem(o, k);
    return cJSON_IsNumber(v) ? v->valuedouble : 0;
}

void load_ship() {
    uint32_t r = settings::machine_revision();
    if (r == s_ship_rev) return;
    s_ship_rev = r;
    Ship s;
    cJSON *o = cJSON_Parse(settings::vessel().c_str());
    if (cJSON_IsObject(o)) {
        s.beam = float(std::clamp(jnum(o, "beam"), 0.0, 80.0));
        s.length = float(std::clamp(jnum(o, "length"), 0.0, 500.0));
        s.draught = float(std::clamp(jnum(o, "draught"), 0.0, 30.0));
        s.speed = float(std::clamp(jnum(o, "speed"), 0.0, 50.0));
        s.height = float(std::clamp(jnum(o, "height"), 0.0, 80.0));
        s.to_bow = float(std::clamp(jnum(o, "to_bow"), 0.0, 500.0));
        s.to_stern = float(std::clamp(jnum(o, "to_stern"), 0.0, 500.0));
        s.mount = int(std::clamp(jnum(o, "mount"), 0.0, 3.0));
        s.zero_heel = float(std::clamp(jnum(o, "z_heel"), -30.0, 30.0));
        s.zero_trim = float(std::clamp(jnum(o, "z_trim"), -30.0, 30.0));
        s.tied = cJSON_IsTrue(cJSON_GetObjectItem(o, "z_tied"));
        s.cal_r = float(std::clamp(jnum(o, "cal_r"), -10.0, 10.0));
        s.cal_p = float(std::clamp(jnum(o, "cal_p"), -10.0, 10.0));
    }
    cJSON_Delete(o);
    std::lock_guard<std::mutex> l(s_mu);
    s_ship = s;
}

// Sensor axes to the ship: (bow, starboard, up). The device lies screen up; the base
// direction of the screen's top edge in sensor axes, then turned by the mount setting.
void to_ship(float x, float y, float z, int mount, float &f, float &s, float &u) {
    // Screen top and screen right in sensor axes (lying screen up, landscape as shown).
    float tx, ty, rx, ry;
    if (board::CARDPUTER) tx = 0, ty = 1, rx = 1, ry = 0;
    else tx = 1, ty = 0, rx = 0, ry = -1;
    float top = x * tx + y * ty, right = x * rx + y * ry;
    u = z;
    switch (mount) {          // where the screen's top points
    case 1: f = -right, s = top; break;     // to starboard
    case 2: f = -top, s = -right; break;    // to the stern
    case 3: f = right, s = -top; break;     // to port
    default: f = top, s = right; break;     // to the bow
    }
}

// Period of a series (samples at HZ) from its autocorrelation: the first peak
// after the first zero crossing, 2..40 s. 0 = no clear period.
float period(const int16_t *h, int n, float &amp) {
    amp = 0;
    if (n < 64) return 0;
    static float x[HIST];
    double mean = 0;
    for (int i = 0; i < n; ++i) mean += h[(s_head - n + i + HIST) % HIST];
    mean /= n;
    double e = 0;
    for (int i = 0; i < n; ++i) {
        x[i] = float(h[(s_head - n + i + HIST) % HIST] - mean);
        e += double(x[i]) * x[i];
    }
    amp = float(std::sqrt(2.0 * e / n));
    if (e <= 0) return 0;
    int lo = int(2 * HZ), hi = std::min(int(40 * HZ), n / 2);
    auto r = [&](int L) {
        double s = 0;
        for (int i = 0; i + L < n; ++i) s += double(x[i]) * x[i + L];
        return s / e * n / (n - L);
    };
    bool neg = false;
    double prev = r(lo - 1), cur = r(lo);
    for (int L = lo; L < hi; ++L) {
        double next = r(L + 1);
        if (cur < 0) neg = true;
        if (neg && cur > 0.2 && cur >= prev && cur >= next) {
            double d = prev - 2 * cur + next;
            double off = d < 0 ? 0.5 * (prev - next) / d : 0;
            return float((L + off) / HZ);
        }
        prev = cur, cur = next;
    }
    return 0;
}

void add_log(const State &st) {
    LogEntry e;
    time_t now = time(nullptr);
    e.t = now > 1700000000 ? uint32_t(now) : 0;
    e.up = uint32_t(esp_timer_get_time() / 60000000);
    e.heel = int16_t(std::lround(st.heel * 10)), e.trim = int16_t(std::lround(st.trim * 10));
    e.roll_t = uint16_t(std::lround(st.roll_t * 10)), e.roll_amp = uint16_t(std::lround(st.roll_amp * 10));
    e.pitch_t = uint16_t(std::lround(st.pitch_t * 10)), e.az = uint16_t(std::lround(st.az_rms * 1000));
    e.slams = uint16_t(st.slams_h);
    if (!s_log) {   // Cardputer: no copy in RAM, append in NVS through a short-lived buffer
        std::vector<LogEntry> v = log();
        if (v.size() >= size_t(LOG_N)) v.erase(v.begin(), v.begin() + (v.size() - LOG_N + 1));
        v.push_back(e);
        nvs_handle_t h;
        if (nvs_open("vibro", NVS_READWRITE, &h) == ESP_OK) {
            nvs_set_blob(h, "brlog", v.data(), v.size() * sizeof(LogEntry));
            nvs_commit(h);
            nvs_close(h);
        }
        return;
    }
    std::lock_guard<std::mutex> l(s_mu);
    if (s_log_n == LOG_N) std::move(s_log + 1, s_log + LOG_N, s_log), --s_log_n;
    s_log[s_log_n++] = e;
    nvs_handle_t h;
    if (nvs_open("vibro", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, "brlog", s_log, s_log_n * sizeof(LogEntry));
        nvs_commit(h);
        nvs_close(h);
    }
}

bool alloc_bufs();
void free_bufs();

void load_log() {
    nvs_handle_t h;
    if (nvs_open("vibro", NVS_READONLY, &h) != ESP_OK) return;
    size_t len = LOG_N * sizeof(LogEntry);
    if (nvs_get_blob(h, "brlog", s_log, &len) == ESP_OK) s_log_n = int(len / sizeof(LogEntry));
    nvs_close(h);
}

// The sensor tilt (device frame: r = right side down, p = top edge up) seen in ship axes.
void cal_ship(const Ship &sh, float &h, float &t) {
    switch (sh.mount) {
    case 1: h = -sh.cal_p, t = sh.cal_r; break;    // top to starboard: right side is aft
    case 2: h = -sh.cal_r, t = -sh.cal_p; break;
    case 3: h = sh.cal_p, t = -sh.cal_r; break;    // top to port: right side is forward
    default: h = sh.cal_r, t = sh.cal_p; break;
    }
}
// Ship axes back to the device frame.
void ship_cal(int mount, float h, float t, float &r, float &p) {
    switch (mount) {
    case 1: p = -h, r = t; break;
    case 2: r = -h, p = -t; break;
    case 3: p = h, r = -t; break;
    default: r = h, p = t; break;
    }
}

void save_keys(std::initializer_list<std::pair<const char *, float>> kv, int tied) {
    cJSON *o = cJSON_Parse(settings::vessel().c_str());
    if (!cJSON_IsObject(o)) cJSON_Delete(o), o = cJSON_CreateObject();
    for (auto &x : kv) {
        cJSON_DeleteItemFromObject(o, x.first);
        if (x.second != 0) cJSON_AddNumberToObject(o, x.first, std::round(x.second * 100) / 100);
    }
    if (tied >= 0) {
        cJSON_DeleteItemFromObject(o, "z_tied");
        if (tied) cJSON_AddTrueToObject(o, "z_tied");
    }
    char *p = cJSON_PrintUnformatted(o);
    if (p) settings::set_vessel(p);
    cJSON_free(p);
    cJSON_Delete(o);
}

void task(void *) {
    constexpr int CHUNK = 32;
    float buf[CHUNK * 3];
    uint64_t next = 0;
    uint32_t sess = 0;
    double sx = 0, sy = 0, sz = 0;
    int sn = 0, per_block = 400;
    float gf = 0, gs = 0, gu = 1;       // slow gravity, ship axes (~1 min)
    float heel = 0, trim = 0;
    bool have_g = false;
    int64_t last_calc = 0, last_log = esp_timer_get_time();
    int64_t retry_at = 0;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(50));
        load_ship();
        int64_t t_now = esp_timer_get_time();
        if (!s_want) {
            if (s_roll) {
                free_bufs();
                have_g = false, heel = trim = 0, sess = 0, sx = sy = sz = 0, sn = 0;
            }
            continue;
        }
        if (!s_roll) {
            // Give the analysis a second to take its blocks back first (it may be coming back from the sound meter).
            if (t_now - s_want_since < 1500000 || t_now < retry_at) continue;
            if (!alloc_bufs()) {
                retry_at = t_now + 5000000;
                continue;
            }
            sess = 0, last_log = t_now;
        }
        Ship sh;
        {
            std::lock_guard<std::mutex> l(s_mu);
            sh = s_ship;
        }
        acq::Status st = acq::status(acq::CH_INT);
        if (!st.running) continue;
        if (st.session != sess) {
            sess = st.session;
            next = acq::head(acq::CH_INT);
            sx = sy = sz = 0, sn = 0;
            per_block = std::max(1, int(acq::rate(acq::CH_INT) / HZ + 0.5f));
        }
        uint64_t head = acq::head(acq::CH_INT);
        if (head > next + 4000) next = head - 4000;   // fell behind: skip
        while (next + CHUNK <= head) {
            if (!acq::copy(acq::CH_INT, next, CHUNK, buf, sess)) { next = head; break; }
            next += CHUNK;
            for (int i = 0; i < CHUNK; ++i) {
                sx += buf[3 * i], sy += buf[3 * i + 1], sz += buf[3 * i + 2];
                if (++sn < per_block) continue;
                float f, s, u;
                to_ship(float(sx / sn), float(sy / sn), float(sz / sn), sh.mount, f, s, u);
                sx = sy = sz = 0, sn = 0;
                // Gravity: slow mean; the swing about it is the motion.
                const float k = have_g ? 1.f / (60 * HZ) : 1.f;
                gf += k * (f - gf), gs += k * (s - gs), gu += k * (u - gu);
                have_g = true;
                float g = std::sqrt(gf * gf + gs * gs + gu * gu);
                float ch, ct;
                cal_ship(sh, ch, ct);
                float roll = std::atan2(-s, u) / RAD - ch - sh.zero_heel;
                float pitch = std::atan2(f, std::sqrt(s * s + u * u)) / RAD - ct - sh.zero_trim;
                float az = g > 0 ? (f * gf + s * gs + u * gu) / g - g : 0;
                heel += k * (roll - heel), trim += k * (pitch - trim);
                std::lock_guard<std::mutex> l(s_mu);
                s_roll[s_head] = int16_t(std::clamp(roll * 100.f, -32000.f, 32000.f));
                s_pitch[s_head] = int16_t(std::clamp(pitch * 100.f, -32000.f, 32000.f));
                s_az[s_head] = int16_t(std::clamp(az * 10000.f, -32000.f, 32000.f));
                s_head = (s_head + 1) % HIST;
                s_count = std::min(s_count + 1, HIST);
                int64_t now = esp_timer_get_time();
                if (std::fabs(az) > SLAM_G && now - s_slam_t[(s_slam_head + 63) % 64] > 2000000)
                    s_slam_t[s_slam_head] = now, s_slam_head = (s_slam_head + 1) % 64;
                s_state.roll_now = roll, s_state.pitch_now = pitch;
                s_state.heel = heel, s_state.trim = trim;
                s_state.ready = s_count >= int(10 * HZ);
            }
        }
        if (s_req) {
            int req = s_req;
            s_req = 0;
            // The mean of the last 30 s, not the slow one-minute filter: the device may have just been put down.
            float mh = 0, mt = 0;
            int m;
            {
                std::lock_guard<std::mutex> l(s_mu);
                m = std::min(s_count, int(30 * HZ));
                for (int i = 1; i <= m; ++i) {
                    int j = (s_head - i + HIST) % HIST;
                    mh += s_roll[j], mt += s_pitch[j];
                }
                if (m) mh /= 100.f * m, mt /= 100.f * m;
            }
            float ch, ct;
            cal_ship(sh, ch, ct);
            float rh = mh + ch + sh.zero_heel, rt = mt + ct + sh.zero_trim;   // raw: what the sensor says
            float nch = ch, nct = ct, nzh = sh.zero_heel, nzt = sh.zero_trim;
            if (m < int(10 * HZ)) req = 0;   // not enough data yet
            if (req == 1) nzh = rh - ch - s_req_heel, nzt = rt - ct - s_req_trim;
            if (req == 2) nzh = nzt = 0;
            if (req == 3) nch = rh, nct = rt, nzh = nzt = 0;   // level surface: everything is the sensor
            if (req == 4) s_turn_h = rh, s_turn_t = rt, s_turn1 = true;
            if (req == 5) {
                // Turned half round: the sensor's own tilt changes sign in ship axes, the surface does not.
                nch = (s_turn_h - rh) / 2, nct = (s_turn_t - rt) / 2, s_turn1 = false;
                if (nzh != 0 || nzt != 0) nzh += ch - nch, nzt += ct - nct;   // keep a tie to the ship as it was
            }
            if (req && req != 4) {
                float dh = (ch + sh.zero_heel) - (nch + nzh), dt = (ct + sh.zero_trim) - (nct + nzt);
                {
                    std::lock_guard<std::mutex> l(s_mu);
                    int16_t ih = int16_t(std::lround(dh * 100)), it = int16_t(std::lround(dt * 100));
                    for (int i = 0; i < HIST; ++i) s_roll[i] += ih, s_pitch[i] += it;
                    heel += dh, trim += dt;
                    s_state.heel = heel, s_state.trim = trim;
                }
                float cr, cp;
                ship_cal(sh.mount, nch, nct, cr, cp);
                save_keys({{"cal_r", cr}, {"cal_p", cp}, {"z_heel", nzh}, {"z_trim", nzt}}, req == 1 ? 1 : req == 2 || req == 3 ? 0 : -1);
                ESP_LOGI(TAG, "Calibration %d: sensor %.2f %.2f, installation %.2f %.2f", req, cr, cp, nzh, nzt);
            }
        }
        int64_t now = esp_timer_get_time();
        if (now - last_calc < 2000000) continue;
        last_calc = now;
        // Periods, amplitudes, accelerations: on a copy of the history.
        State r;
        int n;
        {
            std::lock_guard<std::mutex> l(s_mu);
            r = s_state;
            n = s_count;
        }
        // A period only when there is a swing to time: on a quay the noise has "periods" too.
        float a;
        r.roll_t = period(s_roll, n, a), r.roll_amp = a / 100.f;
        if (r.roll_amp < 0.3f) r.roll_t = 0;
        r.pitch_t = period(s_pitch, n, a), r.pitch_amp = a / 100.f;
        if (r.pitch_amp < 0.2f) r.pitch_t = 0;
        r.heave_t = period(s_az, n, a);
        if (a / 10000.f < 0.007f) r.heave_t = 0;   // about 0.005 g RMS
        double e = 0;
        int mx = 0;
        for (int i = 0; i < n; ++i) {
            int v = s_az[(s_head - n + i + HIST) % HIST];
            e += double(v) * v, mx = std::max(mx, std::abs(v));
        }
        r.az_rms = n ? float(std::sqrt(e / n)) / 10000.f : 0;
        r.az_max = mx / 10000.f;
        r.slams_h = 0;
        for (int64_t t : s_slam_t)
            if (t > 0 && now - t < 3600LL * 1000000) ++r.slams_h;
        r.seconds = n / HZ;
        // GM from the roll period (IMO: T = 2 C B / sqrt(GM)); rough by nature.
        r.gm = 0;
        if (sh.beam > 0 && r.roll_t > 0 && r.roll_amp >= 0.5f) {
            float c = sh.draught > 0 && sh.length > 0 ? 0.373f + 0.023f * sh.beam / sh.draught - 0.043f * sh.length / 100.f : 0.4f;
            c = std::clamp(c, 0.3f, 0.5f);
            r.gm = std::pow(2 * c * sh.beam / r.roll_t, 2.f);
        }
        r.a_bow = 0;
        if (sh.to_bow > 0 && r.pitch_t > 0)
            r.a_bow = std::pow(2 * float(M_PI) / r.pitch_t, 2.f) * r.pitch_amp * RAD * sh.to_bow / 9.81f;
        r.resonance = 0;
        if (r.roll_t > 0 && r.heave_t > 0 && r.roll_amp >= 2.f) {
            float q = r.roll_t / r.heave_t;
            if (q > 1.8f && q < 2.3f) r.resonance = 1;
            else if (q > 0.85f && q < 1.15f) r.resonance = 2;
        }
        {
            std::lock_guard<std::mutex> l(s_mu);
            r.roll_now = s_state.roll_now, r.pitch_now = s_state.pitch_now;
            r.heel = s_state.heel, r.trim = s_state.trim, r.ready = s_state.ready;
            s_state = r;
        }
        if (now - last_log >= LOG_EVERY_US && r.ready) {
            last_log = now;
            add_log(r);
        }
    }
}
bool alloc_bufs() {
    auto a16 = [](size_t n) { return static_cast<int16_t *>(heap_caps_calloc(n, sizeof(int16_t), board::big_caps())); };
    int16_t *r = a16(HIST), *p = a16(HIST), *z = a16(HIST);
    // The log stays in NVS only on the Cardputer (no PSRAM): 2.9 KB less while the bridge runs.
    auto *lg = board::HAS_PSRAM ? static_cast<LogEntry *>(heap_caps_calloc(LOG_N, sizeof(LogEntry), board::big_caps())) : nullptr;
    if (!r || !p || !z || (board::HAS_PSRAM && !lg)) {
        heap_caps_free(r), heap_caps_free(p), heap_caps_free(z), heap_caps_free(lg);
        ESP_LOGW(TAG, "No memory for the bridge, will retry");
        return false;
    }
    std::lock_guard<std::mutex> l(s_mu);
    s_roll = r, s_pitch = p, s_az = z, s_log = lg;
    s_head = s_count = 0, s_log_n = 0;
    s_state = State();
    if (s_log) load_log();
    return true;
}

void free_bufs() {
    std::lock_guard<std::mutex> l(s_mu);
    heap_caps_free(s_roll), heap_caps_free(s_pitch), heap_caps_free(s_az), heap_caps_free(s_log);
    s_roll = s_pitch = s_az = nullptr, s_log = nullptr, s_log_n = 0, s_count = 0;
    s_state = State();
}
}  // namespace

void start() {
    if (xTaskCreatePinnedToCoreWithCaps(task, "bridge", 4096, nullptr, 2, nullptr, 1, board::big_caps()) != pdPASS)
        ESP_LOGE(TAG, "No memory for the bridge task");
}

void enable(bool on) {
    if (on && !s_want) s_want_since = esp_timer_get_time();
    if (!board::CARDPUTER) on = true;
    s_want = on;
}

State state() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_state;
}

Ship ship() {
    std::lock_guard<std::mutex> l(s_mu);
    return s_ship;
}

std::vector<LogEntry> log() {
    {
        std::lock_guard<std::mutex> l(s_mu);
        if (s_log) return std::vector<LogEntry>(s_log, s_log + s_log_n);
    }
    std::vector<LogEntry> v(LOG_N);   // bridge off (Cardputer): straight from NVS
    size_t len = LOG_N * sizeof(LogEntry);
    nvs_handle_t h;
    if (nvs_open("vibro", NVS_READONLY, &h) != ESP_OK) return {};
    if (nvs_get_blob(h, "brlog", v.data(), &len) != ESP_OK) len = 0;
    nvs_close(h);
    v.resize(len / sizeof(LogEntry));
    return v;
}

void zero(float heel_now, float trim_now) {
    s_req_heel = std::clamp(heel_now, -20.f, 20.f), s_req_trim = std::clamp(trim_now, -10.f, 10.f);
    s_req = 1;
}
void unzero() { s_req = 2; }
void cal_level() { s_req = 3; }
int cal_turn(int step) {
    if (step == 2 && !s_turn1) return 0;
    s_req = step == 2 ? 5 : 4;
    return step == 2 ? 2 : 1;
}

void clear_log() {
    std::lock_guard<std::mutex> l(s_mu);
    s_log_n = 0;
    nvs_handle_t h;
    if (nvs_open("vibro", NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_key(h, "brlog");
        nvs_commit(h);
        nvs_close(h);
    }
}
}  // namespace bridge
