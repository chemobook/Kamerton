#include "records.h"

#include <algorithm>
#include <ctime>
#include <mutex>

#include <cstdio>

#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <nvs.h>

#include "idle.h"

namespace records {
namespace {
const char *TAG = "records";
const char *NS = "kmeas";
std::mutex s_mu;
Rec s_slot[MAX];
bool s_used[MAX] = {};
uint32_t s_next = 1, s_boot = 0;

void key(char *k, int i) { snprintf(k, 8, "s%d", i); }

bool put(int i) {
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return false;
    char k[8];
    key(k, i);
    bool ok = nvs_set_blob(h, k, &s_slot[i], sizeof(Rec)) == ESP_OK && nvs_set_u32(h, "next", s_next) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!ok) ESP_LOGE(TAG, "NVS write failed");
    return ok;
}
bool erase(int i) {
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return false;
    char k[8];
    key(k, i);
    nvs_erase_key(h, k);
    bool ok = nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}
}  // namespace

void begin() {
    std::lock_guard<std::mutex> l(s_mu);
    s_boot = esp_random() | 1;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return;
    uint32_t nx = 0;
    if (nvs_get_u32(h, "next", &nx) == ESP_OK && nx > 0) s_next = nx;
    for (int i = 0; i < MAX; ++i) {
        char k[8];
        key(k, i);
        uint8_t raw[sizeof(Rec) + 8];
        size_t len = sizeof raw;
        Rec r;
        s_used[i] = nvs_get_blob(h, k, raw, &len) == ESP_OK && decode(raw, len, r);
        if (s_used[i]) s_slot[i] = r, s_next = std::max(s_next, r.id + 1);
    }
    nvs_close(h);
}

uint32_t boot_id() { return s_boot; }

int list(Rec *out, int max) {
    std::lock_guard<std::mutex> l(s_mu);
    int n = 0;
    for (int i = 0; i < MAX; ++i)
        if (s_used[i]) out[n++] = s_slot[i];
    std::sort(out, out + n, [](const Rec &a, const Rec &b) { return a.id > b.id; });
    return std::min(n, max);
}

bool save(const meas::State &m, bool zeroed) {
    if (m.step != meas::DONE) return false;
    Rec r;
    r.sensor = uint8_t(m.sensor), r.kind = uint8_t(m.kind);
    r.flags = (zeroed ? F_ZEROED : 0) | (m.sensor == meas::MAG && m.flag_a ? F_AC : 0) | (m.sensor == meas::MAG && m.flag_b ? F_SAT : 0) | (m.sensor == meas::RPM && m.flag_b ? F_ECHO : 0);
    r.boot = s_boot;
    r.up_s = uint32_t(esp_timer_get_time() / 1000000);
    r.epoch = idle::time_known() ? int64_t(time(nullptr)) : 0;
    r.n = uint16_t(std::min(m.n, 65535)), r.seconds = uint16_t(std::clamp(m.seconds, 0, 65535));
    r.axis_used = m.axis_used >= 0 ? uint8_t(m.axis_used) : 255;
    r.value = m.value, r.sd = m.sd, r.vmin = m.vmin, r.vmax = m.vmax;
    for (int i = 0; i < 6; ++i) r.mean[i] = m.mean[i];
    if (m.sensor == meas::VIB)
        for (int a = 0; a < 3; ++a) r.axes[a] = m.r.axis[a].v_rms_mms;
    r.extra[0] = m.extra0, r.extra[1] = m.extra1;
    std::lock_guard<std::mutex> l(s_mu);
    int slot = -1;
    for (int i = 0; i < MAX && slot < 0; ++i)
        if (!s_used[i]) slot = i;
    int old = -1;
    if (slot < 0) {
        Rec tmp[MAX];
        int idx[MAX];
        int n = 0;
        for (int i = 0; i < MAX; ++i)
            if (s_used[i]) tmp[n] = s_slot[i], idx[n++] = i;
        old = victim(tmp, n);
        slot = old >= 0 ? idx[old] : 0;
    }
    r.id = s_next++;
    Rec keep = s_slot[slot];
    bool was = s_used[slot];
    s_slot[slot] = r, s_used[slot] = true;
    if (!put(slot)) {   // no room: the older ones stay as they were
        s_slot[slot] = keep, s_used[slot] = was;
        --s_next;
        return false;
    }
    return true;
}

bool remove(uint32_t id) {
    std::lock_guard<std::mutex> l(s_mu);
    for (int i = 0; i < MAX; ++i)
        if (s_used[i] && s_slot[i].id == id) {
            if (!erase(i)) return false;
            s_used[i] = false;
            return true;
        }
    return false;
}

bool mark_added(uint32_t id) {
    std::lock_guard<std::mutex> l(s_mu);
    for (int i = 0; i < MAX; ++i)
        if (s_used[i] && s_slot[i].id == id) {
            s_slot[i].flags |= F_ADDED;
            return put(i);
        }
    return false;
}
}  // namespace records
