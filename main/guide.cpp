#include "guide.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace guide {
namespace {
std::mutex s_mu;
State s;
int64_t s_t0 = 0;           // start of the countdown or the measurement
bool s_have_ref = false;
float s_ref[3];             // gravity when the device was last seen at rest
uint32_t s_seq0 = 0;        // result seen when the measurement started

constexpr float MOVED_COS = 0.966f;      // 15 degrees

void go(Step st) {
    s.step = st;
    s.sel = 0;
    s.hint = H_NONE;
}

void count(int64_t now) {
    go(COUNT);
    s_t0 = now;
    s.left = COUNT_S;
    s_have_ref = false;
}

void finish() {
    bool any = false;
    for (auto &p : s.pts) any |= p.done;
    if (!any) { go(CHOOSE); return; }
    if (s.step != SUMMARY) ++s.walk;
    go(SUMMARY);
}

void next_point() {
    if (s.point + 1 < points(s.kind)) { ++s.point; go(POINT); }
    else finish();
}

void begin(Kind k) {
    s.kind = k;
    s.vertical = false;
    s.point = 0;
    for (auto &p : s.pts) p = Point();
}

void take(Opt o, int64_t now) {
    switch (o) {
    case O_PUMP: begin(PUMP); go(POSE); break;
    case O_ENGINE: begin(ENGINE); go(POSE); break;
    case O_UNIT: begin(UNIT); count(now); break;
    case O_HORIZ: s.vertical = false; go(POINT); break;
    case O_VERT: s.vertical = true; go(POINT); break;
    case O_BACK: go(CHOOSE); break;
    case O_GO: case O_AGAIN: count(now); break;
    case O_SKIP: case O_NEXT: next_point(); break;
    case O_FINISH: finish(); break;
    case O_NEW: go(CHOOSE); break;
    default: break;
    }
}

int opts(const State &st, Opt o[3]) {
    auto set = [&](Opt a, Opt b, Opt c) { o[0] = a, o[1] = b, o[2] = c; return c != O_NONE ? 3 : b != O_NONE ? 2 : a != O_NONE ? 1 : 0; };
    switch (st.step) {
    case CHOOSE: return set(O_PUMP, O_ENGINE, O_UNIT);
    case POSE: return set(O_HORIZ, O_VERT, O_BACK);
    case POINT: {
        bool any = false;
        for (auto &p : st.pts) any |= p.done;
        return set(O_GO, O_SKIP, any ? O_FINISH : O_BACK);
    }
    case RESULT:
        if (st.kind == UNIT) return set(O_FINISH, O_AGAIN, O_NONE);
        return set(O_NEXT, O_AGAIN, st.point + 1 < points(st.kind) ? O_FINISH : O_NONE);
    case SUMMARY: return set(O_NEW, O_NONE, O_NONE);
    default: return set(O_NONE, O_NONE, O_NONE);
    }
}

void stop() {
    if (s.step != COUNT && s.step != MEASURE) return;
    go(s.kind == UNIT ? CHOOSE : POINT);
}

// The velocities of the point by direction, and its headline.
void store(const analysis::Result &r, int shaft) {
    Point p;
    p.done = true;
    orient::Axes o = orient::solve(r.grav, shaft, s.vertical);
    bool dirs = s.kind != UNIT && o.known;
    for (int a = 0; a < 3; ++a) {
        float v = r.axis[a].v_rms_mms;
        if (dirs) {
            int d = o.role[a] == orient::A ? 2 : o.role[a] == orient::H ? 1 : 0;   // V and H2 go first
            p.dir[d] = v;
            if (d == 2) continue;
        }
        p.v = std::max(p.v, v);
    }
    s.ab = r.iso_ab, s.bc = r.iso_bc, s.cd = r.iso_cd;
    if (s.kind == PUMP && s.ab > 0)
        p.zone = p.v < s.ab ? analysis::ZONE_A : p.v < s.bc ? analysis::ZONE_B : p.v < s.cd ? analysis::ZONE_C : analysis::ZONE_D;
    s.pts[s.point] = p;
}
}  // namespace

State state() {
    std::lock_guard<std::mutex> l(s_mu);
    return s;
}

int points(Kind k) { return k == PUMP ? 4 : k == ENGINE ? 2 : 1; }

int options(const State &st, Opt o[3]) { return opts(st, o); }

int worst(const State &st) {
    int w = -1;
    for (int i = 0; i < points(st.kind); ++i)
        if (st.pts[i].done && (w < 0 || st.pts[i].v > st.pts[w].v)) w = i;
    return w;
}

bool click(int64_t) {
    std::lock_guard<std::mutex> l(s_mu);
    if (s.step == COUNT || s.step == MEASURE) { stop(); return true; }
    Opt o[3];
    int n = opts(s, o);
    if (s.step == CHOOSE && s.sel + 1 >= n) { s.sel = 0; return false; }
    s.sel = (s.sel + 1) % n;
    return true;
}

void hold(int64_t now) {
    std::lock_guard<std::mutex> l(s_mu);
    Opt o[3];
    int n = opts(s, o);
    if (n) take(o[s.sel], now);
}

bool choose(Opt want, int64_t now) {
    std::lock_guard<std::mutex> l(s_mu);
    Opt o[3];
    int n = opts(s, o);
    for (int i = 0; i < n; ++i)
        if (o[i] == want) { take(want, now); return true; }
    return false;
}

void cancel() {
    std::lock_guard<std::mutex> l(s_mu);
    stop();
}

void reset() {
    std::lock_guard<std::mutex> l(s_mu);
    go(CHOOSE);
}

bool tick(int64_t now, const analysis::Result &r, bool sensor_ok, int need, int shaft) {
    std::lock_guard<std::mutex> l(s_mu);
    if (s.step != COUNT && s.step != MEASURE) return false;
    if (!sensor_ok) {
        count(now);
        s.hint = H_NO_SENSOR;
        return false;
    }
    float m = std::sqrt(r.grav[0] * r.grav[0] + r.grav[1] * r.grav[1] + r.grav[2] * r.grav[2]);
    // Right after a restart of the analysis the old result is still the latest one: nothing to compare yet.
    bool fresh = r.seq && m > 0.6f && m < 1.4f;
    bool moved = false, misfit = false;
    if (fresh) {
        if (s_have_ref) {
            float rm = std::sqrt(s_ref[0] * s_ref[0] + s_ref[1] * s_ref[1] + s_ref[2] * s_ref[2]);
            moved = (r.grav[0] * s_ref[0] + r.grav[1] * s_ref[1] + r.grav[2] * s_ref[2]) / (m * rm) < MOVED_COS;
        }
        if (moved || !s_have_ref) {
            for (int a = 0; a < 3; ++a) s_ref[a] = r.grav[a];
            s_have_ref = true;
        }
        if (s.kind != UNIT) {
            orient::Axes o = orient::solve(r.grav, orient::SHAFT_AUTO, false);
            int along = shaft >= 0 && shaft < 3 ? shaft : 0;   // the long side
            misfit = o.known && (o.up == along) != s.vertical;
        }
    }
    if (moved || misfit) {
        count(now);
        s_have_ref = fresh;
        s.hint = misfit ? H_ALONG : H_MOVED;
        return false;
    }
    float t = float(now - s_t0) * 1e-6f;
    if (s.step == COUNT) {
        s.left = std::clamp(COUNT_S - int(t), 0, COUNT_S);
        if (t > 4) s.hint = H_NONE;
        if (t < COUNT_S || !fresh) return false;
        go(MEASURE);
        s.progress = 0;
        s_t0 = now;
        s_seq0 = r.seq;
        return true;
    }
    need = std::clamp(need, 1, 32);
    bool own = r.seq != s_seq0 && t > 1.0f;   // a result of this measurement
    float part = own ? float(std::min(r.averages, need)) / need : 0;
    s.progress = std::min(0.99f, std::min(part, t / 5.0f));
    if (own && t >= 5.0f && (r.averages >= need || t > 60)) {
        store(r, shaft);
        go(RESULT);
    } else if (t > 90) {
        count(now);
        s.hint = H_NO_SENSOR;
    }
    return false;
}
}  // namespace guide
