#include "guide.h"

#include "board.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

namespace guide {
namespace {
std::mutex s_mu;
State s;
int64_t s_t0 = 0;           // start of the countdown or the measurement
bool s_have_ref = false;
float s_ref[3];             // gravity when the device was last seen at rest
uint32_t s_seq0 = 0;
bool s_mag_skip = false;
double s_mb = 0, s_mac = 0;   // sums over the measurement in work
float s_mhz = 0;
int s_mn = 0;        // result seen when the measurement started

constexpr float MOVED_COS = 0.966f;      // 15 degrees

constexpr bool ASK_HOW = !board::CARDPUTER;   // the stick asks "express or full"; the Cardputer goes on as before

void go(Step st) {
    if (st == CHOOSE) s.express = false, s.via_how = false;
    s.step = st;
    s.sel = 0;
    s.hint = H_NONE;
}

void count(int64_t now) {
    go(COUNT);
    s_t0 = now;
    s.left = s.count_s;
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

// web = the page chose it: it has its own way to say express or full (a full walk), so the question is for the stick's buttons only.
void after_choice(bool web) {
    if (ASK_HOW && !web) s.via_how = true, go(HOW);
    else go(POINT);
}

void take(Opt o, int64_t now, bool web) {
    switch (o) {
    case O_HORIZ: begin(PUMP); after_choice(web); break;
    case O_VERT: begin(PUMP); s.vertical = true; after_choice(web); break;
    case O_UNIT: begin(UNIT); after_choice(web); break;
    case O_EXPRESS: s.express = true; go(POINT); break;
    case O_FULL: s.express = false; go(POINT); break;
    case O_BACK: go(s.step == POINT && s.via_how ? HOW : CHOOSE); break;
    case O_GO: case O_AGAIN: count(now); break;
    case O_NEXT:
        while (s.point + 1 < points(s.kind) && s.pts[s.point + 1].done) ++s.point;   // the page may go out of order
        next_point();
        break;
    case O_SKIP:
        if (s.express) { s.point = (s.point + 1) % points(s.kind); go(POINT); }   // express: the next point to choose from, round and round
        else next_point();
        break;
    case O_FINISH: finish(); break;
    case O_NEW: go(CHOOSE); break;
    default: break;
    }
}

int opts(const State &st, Opt o[3]) {
    auto set = [&](Opt a, Opt b, Opt c) { o[0] = a, o[1] = b, o[2] = c; return c != O_NONE ? 3 : b != O_NONE ? 2 : a != O_NONE ? 1 : 0; };
    switch (st.step) {
    case CHOOSE: return set(O_HORIZ, O_VERT, O_UNIT);
    case HOW: return set(O_EXPRESS, O_FULL, O_BACK);
    case POINT: {
        if (st.kind == UNIT && st.express) return set(O_GO, O_BACK, O_NONE);
        if (st.express) return set(O_GO, O_SKIP, O_BACK);
        bool any = false;
        for (auto &p : st.pts) any |= p.done;
        return set(O_GO, O_SKIP, any ? O_FINISH : O_BACK);
    }
    case RESULT:
        if (st.express) return st.kind == UNIT ? set(O_AGAIN, O_NEW, O_NONE) : set(O_AGAIN, O_SKIP, O_NEW);
        return set(O_NEXT, O_AGAIN, st.point + 1 < points(st.kind) ? O_FINISH : O_NONE);
    case SUMMARY: return set(O_NEW, O_NONE, O_NONE);
    default: return set(O_NONE, O_NONE, O_NONE);
    }
}

void stop() {
    if (s.step != COUNT && s.step != MEASURE) return;
    go(POINT);
}

// The limits to judge by. A unit: by its power (ISO 10816-1, see analysis.cpp), unknown without it. A pump: its
// passport; with none, or with that of a unit, the general pump norm, unless the limits in the settings were changed.
void limits(const analysis::Result &r) {
    const char *n = r.iso_name ? r.iso_name : "";
    const bool unit = !strncmp(n, "10816-1 ", 8), plain = !strcmp(n, "set") && r.iso_ab == 1.4f && r.iso_bc == 2.8f && r.iso_cd == 4.5f;
    s.ab = r.iso_ab, s.bc = r.iso_bc, s.cd = r.iso_cd;
    if (s.kind == UNIT && !unit) s.ab = s.bc = s.cd = 0;
    if (s.kind == PUMP && (unit || plain)) s.ab = 3.2f, s.bc = 5.1f, s.cd = 8.5f;     // ISO 10816-7, category II
    if (s.express && s.kind == PUMP && (unit || plain)) s.ab = s.bc = s.cd = 0;        // express with no norm given: the figure only, no zone
    for (auto &p : s.pts)
        p.zone = !p.done || s.ab <= 0 ? analysis::ZONE_NONE : p.v < s.ab ? analysis::ZONE_A : p.v < s.bc ? analysis::ZONE_B : p.v < s.cd ? analysis::ZONE_C : analysis::ZONE_D;
    for (auto &p : s.pts)
        if (p.over && p.zone != analysis::ZONE_D) p.zone = analysis::ZONE_NONE;
}

// The velocities of the point by direction, and its headline.
void store(const analysis::Result &r, int shaft) {
    Point p;
    p.done = true;
    p.over = r.overload;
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
    if (s.kind == UNIT && !s.express) {   // a full walk on a unit: point 0 the vertical reading (the axis along gravity), point 1 the horizontal one (the larger of the other two)
        int g = 0;
        for (int a = 1; a < 3; ++a)
            if (std::fabs(r.grav[a]) > std::fabs(r.grav[g])) g = a;
        float h = 0;
        for (int a = 0; a < 3; ++a)
            if (a != g) h = std::max(h, r.axis[a].v_rms_mms);
        p.v = s.point == 0 ? r.axis[g].v_rms_mms : h;
    }
    if (s_mn > 0 && !s_mag_skip) p.mag = true, p.mag_b = float(s_mb / s_mn), p.mag_ac = float(s_mac / s_mn), p.mag_hz = s_mhz;
    s.pts[s.point] = p;
    limits(r);
}
}  // namespace

State state() {
    std::lock_guard<std::mutex> l(s_mu);
    return s;
}

int points(Kind k) { return k == PUMP ? 4 : 2; }   // a pump: motor and pump, each at the coupling and at the far end. A unit (full walk): two readings at the same place, vertical and horizontal; the express check is one point

int options(const State &st, Opt o[3]) { return opts(st, o); }

bool phone_only(const State &st) {
    return ASK_HOW && !st.express && (st.step == POINT || st.step == RESULT || st.step == SUMMARY);
}

Link phone_link(bool page_open, int ap_stations, bool sta_only) {
    if (page_open) return LINK_PAGE;
    return ap_stations > 0 || sta_only ? LINK_NET : LINK_NONE;
}

int worst(const State &st) {
    // An overloaded point is worse than its figure says: first, unless another one is in D already.
    bool d = false;
    for (int i = 0; i < points(st.kind); ++i) d |= st.pts[i].done && st.pts[i].zone == analysis::ZONE_D;
    auto bad = [&](int i) { return st.pts[i].v + (st.pts[i].over && !d ? 1e5f : 0); };
    int w = -1;
    for (int i = 0; i < points(st.kind); ++i)
        if (st.pts[i].done && (w < 0 || bad(i) > bad(w))) w = i;
    return w;
}

bool click(int64_t) {
    std::lock_guard<std::mutex> l(s_mu);
    if (s.step == COUNT || s.step == MEASURE) { stop(); return true; }
    if (phone_only(s)) return true;   // the points, start, repeat and summary: from the phone
    Opt o[3];
    int n = opts(s, o);
    if ((s.step == CHOOSE || s.step == HOW) && s.sel + 1 >= n) { s.sel = 0; return false; }
    s.sel = (s.sel + 1) % n;
    return true;
}

void hold(int64_t now) {
    std::lock_guard<std::mutex> l(s_mu);
    if (phone_only(s)) { take(O_BACK, now, false); return; }   // the only thing the stick does here: out, back
    Opt o[3];
    int n = opts(s, o);
    if (n) take(o[s.sel], now, false);
}

bool choose(Opt want, int64_t now) {
    std::lock_guard<std::mutex> l(s_mu);
    Opt o[3];
    int n = opts(s, o);
    for (int i = 0; i < n; ++i)
        if (o[i] == want) { take(want, now, true); return true; }
    return false;
}

bool point(int i) {
    std::lock_guard<std::mutex> l(s_mu);
    if ((s.step != POINT && s.step != RESULT) || i < 0 || i >= points(s.kind)) return false;
    s.point = i;
    go(POINT);
    return true;
}

void timer(int seconds) {
    std::lock_guard<std::mutex> l(s_mu);
    s.count_s = std::clamp(seconds, 5, 120);
}

void mag_feed(bool valid, float b, float ac, float hz) {
    std::lock_guard<std::mutex> l(s_mu);
    if (s.step != MEASURE) { if (s.step != COUNT) return; s_mb = s_mac = 0, s_mn = 0, s_mhz = 0; return; }   // the countdown clears it
    if (!valid) return;
    s_mb += b, s_mac += ac, ++s_mn;
    s_mhz = hz;
}
void enter() {
    std::lock_guard<std::mutex> l(s_mu);
    stop();
    bool any = false;
    for (auto &p : s.pts) any |= p.done;
    if (s.express || !any) go(CHOOSE);   // a half-done full walk stays: the phone has it too
}
void mag_skip(bool skip) { std::lock_guard<std::mutex> l(s_mu); s_mag_skip = skip; }
bool mag_skipped() { std::lock_guard<std::mutex> l(s_mu); return s_mag_skip; }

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
    // The passport may be chosen after the measurement: judge by it then.
    if ((s.step == RESULT || s.step == SUMMARY) && r.seq && r.iso_ab > 0) limits(r);
    if (s.step != COUNT && s.step != MEASURE) return false;
    if (!sensor_ok) {
        count(now);
        s.hint = H_NO_SENSOR;
        return false;
    }
    float m = std::sqrt(r.grav[0] * r.grav[0] + r.grav[1] * r.grav[1] + r.grav[2] * r.grav[2]);
    // Right after a restart of the analysis the old result is still the latest one: nothing to compare yet.
    bool fresh = r.seq && m > 0.6f && m < 1.4f;
    bool moved = false;
    Hint misfit = H_NONE;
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
            if (o.known && (o.up == along) != s.vertical) misfit = H_ALONG;
        } else if (r.main_ch == 0 && r.grav[0] > -0.82f * m) misfit = H_UPRIGHT;   // +x of the built-in sensor looks to the USB
    }
    if (moved || misfit != H_NONE) {
        count(now);
        s_have_ref = fresh;
        s.hint = misfit != H_NONE ? misfit : H_MOVED;
        return false;
    }
    float t = float(now - s_t0) * 1e-6f;
    if (s.step == COUNT) {
        s.left = std::clamp(s.count_s - int(t), 0, s.count_s);
        if (t > 4) s.hint = H_NONE;
        if (t < s.count_s || !fresh) return false;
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
