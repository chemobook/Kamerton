#pragma once
// A measurement taken from the stick's own buttons, as it is kept (records.h): one small record, no heap, no NVS here (so a computer can test it).
#include <cstdint>
#include <cstring>

namespace records {
constexpr int MAX = 10;          // all instruments together
constexpr uint8_t MAGIC = 0xA7;  // changes with the layout: records of another layout are dropped, not misread

enum Flag : uint8_t { F_ADDED = 1, F_ZEROED = 2, F_AC = 4, F_SAT = 8, F_ECHO = 16 };   // added: already on a card or in the analysis page; zeroed: the magnetometer was zeroed

struct Rec {
    uint8_t magic = MAGIC;
    uint8_t sensor = 0;          // meas::Sensor: 0 vib, 1 rpm, 2 snd, 3 mag
    uint8_t kind = 0;            // meas::Kind
    uint8_t flags = 0;
    uint32_t id = 0;             // goes up for ever (also over a switch-off): the page names a record by it
    uint32_t boot = 0;           // which start of the stick took it
    uint32_t up_s = 0;           // seconds since that start when the window ended
    int64_t epoch = 0;           // unix seconds when the stick knew the time, else 0 (the phone can work it out: up_s + boot)
    uint16_t n = 0, seconds = 0; // samples; the window in seconds
    uint8_t axis_used = 255;     // vibration: the axis the figure comes from (255: none)
    uint8_t pad[3] = {};
    float value = 0, sd = 0, vmin = 0, vmax = 0;
    float mean[6] = {};          // channels (sound: dB(A), cavitation, bearings, impacts; field: |B|, x, y, z, ac, hz)
    float axes[3] = {};          // vibration: mm/s RMS per axis
    float extra[2] = {};         // speed: revolutions counted, spread
};
static_assert(sizeof(Rec) <= 128, "a record stays small: ten of them live in a 16 KB NVS together with everything else");

// Which of the kept records makes room for a new one: the oldest of those already added, else the oldest. -1: none kept.
inline int victim(const Rec *r, int n) {
    int best = -1;
    for (int i = 0; i < n; ++i) {
        if (best < 0) { best = i; continue; }
        bool a = r[i].flags & F_ADDED, b = r[best].flags & F_ADDED;
        if (a != b ? a : r[i].id < r[best].id) best = i;
    }
    return best;
}

inline bool decode(const void *p, size_t len, Rec &out) {
    if (len != sizeof(Rec)) return false;
    std::memcpy(&out, p, sizeof(Rec));
    return out.magic == MAGIC && out.id != 0;
}
}  // namespace records
