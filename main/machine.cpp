#include "machine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "dsp.h"

namespace machine {
namespace {
constexpr float PEAK_SNR = 4;   // a named peak: line height over the local noise floor

std::string fmt(const char *f, double v) {
    char b[48];
    snprintf(b, sizeof(b), f, v);
    return b;
}

// Harmonic label: "1×", "2×"; with prefix "ГД 3×".
std::string order_label(const std::string &pre, float h) {
    std::string s = pre;
    if (!s.empty()) s += ' ';
    if (std::fabs(h - std::round(h)) < 1e-3f) s += std::to_string(int(std::round(h)));
    else s += fmt("%.1f", h);
    return s + "×";
}

// Summed (vector) energy of the three axes, or one axis.
struct Spec {
    const Input &in;
    std::vector<float> tot;
    explicit Spec(const Input &i) : in(i), tot(i.bins, 0.0f) {
        for (int a = 0; a < 3; ++a)
            if (in.e[a])
                for (int k = 0; k < in.bins; ++k) tot[k] += in.e[a][k];
    }
    int bin(float hz) const { return int(std::lround(hz / in.df)); }
    // Height (RMS, g) of the strongest line within +-r bins of hz.
    float amp(float hz, int r, int axis = -1) const {
        int c = bin(hz);
        float best = 0;
        for (int k = std::max(1, c - r); k <= std::min(in.bins - 2, c + r); ++k) {
            float e = axis < 0 ? tot[k] : in.e[axis][k];
            best = std::max(best, e);
        }
        return std::sqrt(best * in.enbw);
    }
    // Typical line height around hz (median of the neighbourhood, centre left out).
    float floor_at(float hz, int axis = -1) const {
        int c = bin(hz), w = 24;
        float v[64];
        int n = 0;
        for (int k = std::max(1, c - w); k <= std::min(in.bins - 2, c + w) && n < 64; ++k) {
            if (std::abs(k - c) <= 3) continue;
            v[n++] = axis < 0 ? tot[k] : in.e[axis][k];
        }
        if (!n) return 1e-12f;
        std::nth_element(v, v + n / 2, v + n);
        return std::sqrt(std::max(v[n / 2], 1e-20f) * in.enbw);
    }
    float snr(float hz, int r) const {
        if (hz <= in.df * 2 || hz >= in.f_hi) return 0;
        return amp(hz, r) / std::max(1e-12f, floor_at(hz));
    }
    float interp(int k) const {
        if (k < 1 || k >= in.bins - 1) return k * in.df;
        float l = std::log(tot[k - 1] + 1e-30f), c = std::log(tot[k] + 1e-30f), r = std::log(tot[k + 1] + 1e-30f);
        float den = l - 2 * c + r;
        float d = std::fabs(den) > 1e-12f ? 0.5f * (l - r) / den : 0;
        return (k + std::max(-0.5f, std::min(0.5f, d))) * in.df;
    }
};

struct Range { float lo, hi; };

// Bearings: bore d, outer D, balls Z, ball diameter (mm). Typical deep-groove
// ball bearings; enough to place search corridors, not exact lines.
struct Brg { const char *name; float d, D; int z; float dw; };
const Brg BRG[] = {
    {"6204", 20, 47, 8, 7.94f},   {"6205", 25, 52, 9, 7.94f},   {"6206", 30, 62, 9, 9.53f},
    {"6207", 35, 72, 9, 11.11f},  {"6208", 40, 80, 9, 12.7f},   {"6209", 45, 85, 10, 12.7f},
    {"6210", 50, 90, 10, 12.7f},  {"6211", 55, 100, 10, 14.29f}, {"6212", 60, 110, 10, 15.88f},
    {"6213", 65, 120, 10, 16.67f}, {"6214", 70, 125, 10, 17.46f}, {"6215", 75, 130, 11, 17.46f},
    {"6216", 80, 140, 11, 18.26f}, {"6217", 85, 150, 11, 19.05f}, {"6218", 90, 160, 10, 22.23f},
    {"6220", 100, 180, 10, 25.4f},
    {"6304", 20, 52, 7, 9.53f},   {"6305", 25, 62, 7, 11.51f},  {"6306", 30, 72, 8, 12.3f},
    {"6307", 35, 80, 8, 13.49f},  {"6308", 40, 90, 8, 15.08f},  {"6309", 45, 100, 8, 17.46f},
    {"6310", 50, 110, 8, 19.05f}, {"6311", 55, 120, 8, 20.64f}, {"6312", 60, 130, 8, 22.23f},
    {"6313", 65, 140, 8, 24.0f},  {"6314", 70, 150, 8, 25.4f},  {"6315", 75, 160, 8, 26.99f},
    {"6316", 80, 170, 8, 28.58f}, {"6317", 85, 180, 8, 30.16f}, {"6318", 90, 190, 8, 31.75f},
    {"6320", 100, 215, 8, 36.51f},
};
const float BORES[] = {20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 100};

float brg_order(const Brg &b, const char *what) {
    float pd = 0.5f * (b.d + b.D), r = b.dw / pd;
    if (!strcmp(what, "BPFO")) return 0.5f * b.z * (1 - r);
    if (!strcmp(what, "BPFI")) return 0.5f * b.z * (1 + r);
    if (!strcmp(what, "BSF")) return pd / (2 * b.dw) * (1 - r * r);
    return 0.5f * (1 - r);   // FTF
}
}  // namespace

float line_v(const Input &in, float hz, int axis, int r) {
    if (hz <= in.df || hz >= in.bins * in.df) return 0;
    Spec s(in);
    return s.amp(hz, r, axis) * dsp::G_MM / (2 * dsp::PI * hz);
}

void bearing_orders(float kw, float rpm, const char *name, float &lo, float &hi, std::string *note) {
    // Without kW: the usual spread of deep-groove ball bearings.
    struct R { const char *n; float lo, hi; };
    static const R GEN[] = {{"BPFO", 2.8f, 4.8f}, {"BPFI", 4.2f, 7.2f}, {"BSF", 1.6f, 2.6f}, {"FTF", 0.38f, 0.42f}};
    for (auto &g : GEN)
        if (!strcmp(g.n, name)) { lo = g.lo; hi = g.hi; }
    if (!(kw > 0 && rpm > 100)) {
        if (note) *note = "типовой шарикоподшипник (нет кВт)";
        return;
    }
    // Torque -> shaft at the bearing seat. Land motors: bore ~ 9.5 * T^(1/3)
    // (15 kW 1450 rpm -> 45 mm, 6309). Ship pumps are more compact: take this
    // size and the next smaller one, series 62xx and 63xx.
    float torque = 9550.0f * kw / rpm;
    float bore = 9.5f * std::cbrt(torque);
    int bi = 0;
    for (int i = 0; i < int(sizeof(BORES) / sizeof(BORES[0])); ++i)
        if (std::fabs(BORES[i] - bore) < std::fabs(BORES[bi] - bore)) bi = i;
    float pick[2] = {BORES[bi], BORES[std::max(0, bi - 1)]};
    lo = 1e9f;
    hi = 0;
    std::string names;
    for (const Brg &b : BRG) {
        if (b.d != pick[0] && b.d != pick[1]) continue;
        float o = brg_order(b, name);
        lo = std::min(lo, o);
        hi = std::max(hi, o);
        if (b.d == pick[0]) names += (names.empty() ? "" : " / ") + std::string(b.name);
    }
    lo *= 0.98f;
    hi *= 1.02f;
    if (note) *note = "≈ " + names + ", вал ≈ " + fmt("%.0f мм", pick[0]) + " или меньше";
}

std::vector<Line> other_lines(const Vessel &v, float f_hi, float df, const float scale[5]) {
    std::vector<Line> out;
    auto add_harm = [&](float f0, const std::string &name, int hmax, uint8_t kind) {
        if (f0 <= 0) return;
        int H = std::min(hmax, int(f_hi / f0));
        if (f0 < 6 * df) H = std::min(H, 3);   // too dense: keep the first few only
        for (int h = 1; h <= H; ++h)
            out.push_back({f0 * h, kind, h == 1 ? name : name + "×" + std::to_string(h)});
    };
    auto engine = [&](const Engine &e, const std::string &n, float sc) {
        if (!(e.rpm > 0)) return;
        float fr = e.rpm / 60.0f * sc;
        out.push_back({fr, LINE_FOREIGN, n + " 1×"});
        if (2 * fr < f_hi) out.push_back({2 * fr, LINE_FOREIGN, n + " 2×"});
        if (e.stroke == 4) out.push_back({0.5f * fr, LINE_FOREIGN, n + " 0.5×"});
        if (e.cyl > 0) add_harm(fr * e.cyl / (e.stroke == 2 ? 1.0f : 2.0f), n + " всп", 40, LINE_FOREIGN);
    };
    engine(v.me, "ГД", scale[0]);
    for (int i = 0; i < 3; ++i) engine(v.dg[i], "ДГ" + std::to_string(i + 1), scale[1 + i]);
    float sh = v.shaft_rpm > 0 ? v.shaft_rpm / 60.0f * scale[4]
               : v.me.rpm > 0 && (v.shaft_ratio > 0 || v.prop_blades > 0)
                   ? v.me.rpm / 60.0f * scale[0] / (v.shaft_ratio > 0 ? v.shaft_ratio : 1.0f)
                   : 0;
    if (sh > 0) {
        if (v.shaft_rpm > 0 || v.shaft_ratio > 0) {
            out.push_back({sh, LINE_FOREIGN, "вал 1×"});
            out.push_back({2 * sh, LINE_FOREIGN, "вал 2×"});
        }
        if (v.prop_blades > 0) add_harm(sh * v.prop_blades, "винт", 20, LINE_FOREIGN);
    }
    // Duplicates (an engine's 2x = its firing etc.): keep the first label.
    std::sort(out.begin(), out.end(), [](const Line &a, const Line &b) { return a.hz < b.hz; });
    std::vector<Line> uniq;
    for (auto &l : out) {
        if (l.hz <= 0 || l.hz > f_hi) continue;
        if (!uniq.empty() && std::fabs(uniq.back().hz - l.hz) < 0.5f * df) continue;
        uniq.push_back(l);
    }
    return uniq;
}

void Tracker::reset() {
    rpm_ = conf_ = cand_ = 0;
    cand_n_ = 0;
    peak_ = peak_cand_ = 0;
    peak_n_ = 0;
    mains_vote_ = 0;
    mains_exact_ = 0;
    for (float &s : scale_) s = 1;
}

Output Tracker::update(const Pump &p, const Vessel &vs, const Input &in) {
    Output o;
    Spec sp(in);
    const float df = in.df;
    const int nb = in.bins;

    // ---------- mains ----------
    int set_mains = (!p.all_auto && p.mains > 0) ? p.mains : vs.mains;
    {
        // 2x mains: the electromagnetic line of every induction motor. Ship
        // networks wander a little: search +-1.2 % (wider would catch 4x of a
        // 4-pole or 2x of a 2-pole pump).
        auto best_in = [&](float lo, float hi, float &f) {
            float best = 0;
            for (int k = int(lo / df); k <= int(hi / df) + 1 && k < nb - 1; ++k) {
                float s = sp.snr(k * df, 0);
                if (s > best && sp.tot[k] >= sp.tot[k - 1] && sp.tot[k] >= sp.tot[k + 1]) { best = s; f = sp.interp(k); }
            }
            return best;
        };
        float f100 = 0, f120 = 0;
        float s100 = in.f_hi > 102 ? best_in(98.8f, 101.2f, f100) : 0;
        float s120 = in.f_hi > 122 ? best_in(118.6f, 121.4f, f120) : 0;
        if (s100 >= 6 && s100 > 2 * s120) mains_vote_ = std::min(10, mains_vote_ + 1);
        else if (s120 >= 6 && s120 > 2 * s100) mains_vote_ = std::max(-10, mains_vote_ - 1);
        else if (mains_vote_ > 0) --mains_vote_;
        else if (mains_vote_ < 0) ++mains_vote_;
        int found = mains_vote_ >= 3 ? 50 : mains_vote_ <= -3 ? 60 : 0;
        int use = set_mains ? set_mains : found;
        float fx = use == 50 ? f100 : use == 60 ? f120 : 0;
        float sx = use == 50 ? s100 : use == 60 ? s120 : 0;
        if (fx > 0 && sx >= 6) mains_exact_ = mains_exact_ > 0 ? mains_exact_ + 0.3f * (fx / 2 - mains_exact_) : fx / 2;
        if (use && (mains_exact_ <= 0 || std::fabs(mains_exact_ - use) > use * 0.04f)) mains_exact_ = float(use);
        o.mains_hz = use ? mains_exact_ : 0;
        o.mains_src = set_mains ? 2 : found ? 1 : 0;
    }

    // ---------- other machines: refine their speed by the spectrum ----------
    auto set_score = [&](const std::vector<Line> &ls) {
        float s = 0;
        for (auto &l : ls) s += std::log(std::max(1.0f, sp.snr(l.hz, 0)));
        return s;
    };
    auto refine = [&](int idx, const Vessel &only) {
        float base[5] = {1, 1, 1, 1, 1};
        float s1 = set_score(other_lines(only, in.f_hi, df, base)), best = s1, bs = 1;
        if (s1 <= 0 && scale_[idx] == 1) return;
        for (float s = 0.97f; s <= 1.0301f; s += 0.0005f) {
            float sc[5] = {s, s, s, s, s};
            float v = set_score(other_lines(only, in.f_hi, df, sc));
            if (v > best) { best = v; bs = s; }
        }
        if (best < s1 + 2.0f) bs = 1;   // no clear improvement: trust the typed value
        scale_[idx] += 0.3f * (bs - scale_[idx]);
    };
    {
        Vessel me;
        me.me = vs.me;
        me.shaft_ratio = vs.shaft_ratio;
        me.prop_blades = vs.shaft_rpm > 0 ? 0 : vs.prop_blades;
        if (vs.me.rpm > 0) refine(0, me);
        for (int i = 0; i < 3; ++i)
            if (vs.dg[i].rpm > 0) {
                Vessel d;
                d.dg[i] = vs.dg[i];
                refine(1 + i, d);
            }
        if (vs.shaft_rpm > 0) {
            Vessel s;
            s.shaft_rpm = vs.shaft_rpm;
            s.prop_blades = vs.prop_blades;
            refine(4, s);
        }
    }
    o.me_scale = scale_[0];
    std::vector<Line> other = other_lines(vs, in.f_hi, df, scale_);
    o.skip.assign(nb, 0);
    for (auto &l : other) {
        int c = sp.bin(l.hz);
        for (int k = std::max(0, c - 2); k <= std::min(nb - 1, c + 2); ++k) o.skip[k] = 1;
    }

    // ---------- pump speed ----------
    std::vector<uint8_t> rskip = o.skip;   // + the 2x-mains line
    if (o.mains_hz > 0) {
        int c = sp.bin(2 * o.mains_hz), r = std::max(2, int(std::ceil(0.4f / df)));
        for (int k = std::max(0, c - r); k <= std::min(nb - 1, c + r); ++k) rskip[k] = 1;
    }
    bool manual = !p.all_auto && p.rpm_man > 0;
    float nominal = !p.all_auto && p.rpm_nom > 0 ? p.rpm_nom / 60.0f : 0;
    if (manual) {
        o.rpm_hz = p.rpm_man / 60.0f;
        o.rpm_src = RPM_MANUAL;
        o.rpm_conf = 1;
        o.approx = false;
    } else {
        std::vector<Range> ranges;
        const bool vfd = !p.all_auto && p.drive == DRIVE_VFD;
        if (vfd) {
            // Any speed: synchronous speeds and the nameplate mean nothing here.
        } else if (nominal > 0) {
            ranges.push_back({nominal * 0.94f, nominal * 1.06f});
        } else {
            std::vector<float> mains;
            if (o.mains_hz > 0) mains.push_back(o.mains_hz);
            else { mains.push_back(50); mains.push_back(60); }
            for (float m : mains) {
                if (!p.all_auto && p.poles >= 2) {
                    float sync = 2 * m / p.poles;
                    ranges.push_back({sync * 0.94f, sync * 1.002f});
                } else {
                    for (int poles : {2, 4, 6, 8}) {
                        float sync = 2 * m / poles;
                        ranges.push_back({sync * 0.94f, sync * 1.002f});
                    }
                }
            }
        }
        struct Cand { float hz, score, s1; };
        std::vector<Cand> cands;
        auto harm_snr = [&](float f) {
            int k = sp.bin(f);
            if (k >= nb - 2 || f >= in.f_hi || rskip[k]) return 1.0f;
            return std::max(1.0f, sp.snr(f, 2));
        };
        auto search = [&](const Range &r, bool skip_mains, bool any_speed) {
            for (int k = std::max(2, int(r.lo / df)); k <= int(r.hi / df) + 1 && k < nb - 2; ++k) {
                if (rskip[k]) continue;
                if (sp.tot[k] < sp.tot[k - 1] || sp.tot[k] < sp.tot[k + 1]) continue;
                float f = sp.interp(k);
                if (f < r.lo || f > r.hi) continue;
                if (skip_mains && o.mains_hz > 0 && std::fabs(f - o.mains_hz) < std::max(0.4f, 1.5f * df)) continue;
                float s1 = sp.snr(f, 0);
                if (s1 < 4) continue;
                // Any speed: far more chances to pick up a stray line (a knock,
                // a neighbour): a clear line of its own, a harmonic, a real level.
                if (any_speed && (s1 < 6 || std::max(harm_snr(2 * f), harm_snr(3 * f)) < 3 ||
                                  sp.amp(f, 0) * dsp::G_MM / (2 * dsp::PI * f) < 0.05f))
                    continue;
                float score = std::log(s1) + 0.6f * std::log(harm_snr(2 * f)) + 0.4f * std::log(harm_snr(3 * f));
                cands.push_back({f, score, s1});
            }
        };
        for (auto &r : ranges) search(r, false, false);
        // Any speed: asked for (frequency converter), or nothing near a
        // synchronous speed while the drive is not known. A comb of 1x+2x+3x
        // picks the running speed out of the lines; the line at the mains
        // frequency itself is left out when the drive is unknown (it is
        // usually the motor's electrical line, not a speed).
        bool wide = vfd || (cands.empty() && nominal <= 0 && (p.all_auto || p.drive == DRIVE_AUTO) &&
                            (p.all_auto || p.poles < 2));
        if (wide) search({WIDE_LO_HZ, std::min(WIDE_HI_HZ, in.f_hi / 2)}, !vfd, true);
        float m_hz = 0, m_conf = 0;
        if (!cands.empty()) {
            auto best = *std::max_element(cands.begin(), cands.end(),
                                          [](const Cand &a, const Cand &b) { return a.score < b.score; });
            // A strong 2x (misalignment) or 3x can outscore 1x: prefer the
            // half or the third if it is a clear line of its own.
            Cand top = best;
            for (int div : {2, 3})
                for (auto &c : cands)
                    if (std::fabs(div * c.hz - top.hz) < 2 * df && c.s1 >= 4 && c.score >= 0.5f * top.score &&
                        c.hz < best.hz)
                        best = c;
            m_hz = best.hz;
            m_conf = std::max(0.0f, std::min(1.0f, (best.score - 1.4f) / 3.0f));
        }
        // Smoothing in time; a different speed has to show up 3 times in a row.
        if (m_hz > 0) {
            if (rpm_ > 0 && std::fabs(m_hz - rpm_) < 0.01f * rpm_) {
                rpm_ += 0.3f * (m_hz - rpm_);
                conf_ = 0.7f * conf_ + 0.3f * std::min(1.0f, m_conf + 0.3f);
                cand_n_ = 0;
            } else if ((rpm_ <= 0 || conf_ < 0.15f) && !wide) {
                rpm_ = m_hz;
                conf_ = 0.5f * m_conf;
                cand_n_ = 0;
            } else {
                if (cand_ > 0 && std::fabs(m_hz - cand_) < 0.01f * cand_) ++cand_n_;
                else { cand_ = m_hz; cand_n_ = 1; }
                conf_ *= 0.85f;
                // Any speed has many more lines to mistake: 3 times in a row also to start.
                if (cand_n_ >= 3) { rpm_ = cand_; conf_ = 0.5f * m_conf; cand_n_ = 0; }
            }
        } else {
            conf_ *= wide ? 0.5f : 0.85f;   // any speed: let a lost line go within seconds
            if (conf_ < 0.05f) rpm_ = 0;
        }
        if (rpm_ > 0) {
            o.rpm_hz = rpm_;
            o.rpm_conf = conf_;
            o.rpm_src = RPM_AUTO;
        } else if (nominal > 0) {
            o.rpm_hz = nominal;
            o.rpm_src = RPM_NOMINAL;
        }
    }

    // ---------- lines ----------
    const float fr = o.rpm_hz;
    auto pump_line = [&](float hz, const std::string &lab, uint8_t kind = LINE_PUMP) {
        if (hz > df && hz <= in.f_hi) o.lines.push_back({hz, kind, lab});
    };
    if (fr > 0) {
        for (int h = 1; h <= 4; ++h) pump_line(fr * h, order_label("", float(h)));
        if (!p.all_auto && p.blades > 0) {
            const char *n = p.type == PUMP_SCREW ? "зах" : "лоп";
            pump_line(fr * p.blades, n);
            pump_line(2 * fr * p.blades, std::string(n) + "×2");
        }
        if (!p.all_auto && p.type == PUMP_GEAR && p.z1 > 0) {
            float gmf = fr * p.z1, f2 = p.z2 > 0 ? fr * p.z1 / p.z2 : 0;
            o.gmf_hz = gmf;
            o.gmf_above = gmf > in.f_hi;
            pump_line(gmf, "GMF");
            pump_line(2 * gmf, "2GMF");
            pump_line(3 * gmf, "3GMF");
            pump_line(gmf - fr, "−1×");
            pump_line(gmf + fr, "+1×");
            if (f2 > 0 && std::fabs(f2 - fr) > 2 * df) {
                pump_line(gmf - f2, "−1×вм");
                pump_line(gmf + f2, "+1×вм");
            }
            if (f2 > 0 && std::fabs(f2 - fr) > 2 * df) pump_line(f2, "1×вм");
            int h = in.e[in.head] ? in.head : 0;
            float a = sp.amp(gmf, 2, h);
            if (!o.gmf_above) {
                o.gmf_a = a;
                float sb = sp.amp(gmf - fr, 2, h) + sp.amp(gmf + fr, 2, h);
                if (f2 > 0 && std::fabs(f2 - fr) > 2 * df) sb += sp.amp(gmf - f2, 2, h) + sp.amp(gmf + f2, 2, h);
                o.sb_ratio = a > 0 ? sb / a : 0;
                o.gmf2_ratio = a > 0 && 2 * gmf < in.f_hi ? sp.amp(2 * gmf, 3, h) / a : 0;
            }
        }
        // Bearing: exact lines from coefficients, or corridors.
        const char *names[4] = {"BPFO", "BPFI", "BSF", "FTF"};
        const float coef[4] = {p.bpfo, p.bpfi, p.bsf, p.ftf};
        bool exact = !p.all_auto && !p.bearing_auto && (p.bpfo > 0 || p.bpfi > 0 || p.bsf > 0 || p.ftf > 0);
        float rpm = fr * 60;
        for (int i = 0; i < 4; ++i) {
            Corridor c;
            c.name = names[i];
            float lo, hi;
            if (exact) {
                if (!(coef[i] > 0)) continue;
                lo = coef[i] * 0.985f;
                hi = coef[i] * 1.015f;
                for (int h = 1; h <= (i == 3 ? 1 : 3); ++h)
                    pump_line(fr * coef[i] * h, h == 1 ? names[i] : std::string(names[i]) + "×" + std::to_string(h));
            } else {
                bearing_orders(p.all_auto ? 0 : p.kw, rpm, names[i], lo, hi, i == 0 ? &o.bearing_note : nullptr);
            }
            c.lo = lo * fr;
            c.hi = hi * fr;
            if (c.lo >= in.f_hi) continue;
            double s = 0;
            int h = in.e[in.head] ? in.head : 0;
            for (int k = std::max(1, int(c.lo / df)); k <= std::min(nb - 2, int(c.hi / df) + 1); ++k)
                if (!o.skip[k]) s += in.e[h][k];
            c.a_g = float(std::sqrt(s));
            o.corr.push_back(c);
        }
        int h = in.e[in.head] ? in.head : 0;
        auto vline = [&](float hz, int r) {
            if (hz <= df || hz >= in.f_hi) return 0.0f;
            return sp.amp(hz, r, h) * dsp::G_MM / (2 * dsp::PI * hz);
        };
        o.o1_v = vline(fr, 1);
        o.o2_v = vline(2 * fr, 2);
        if (!p.all_auto && p.blades > 0) o.blade_v = vline(fr * p.blades, 2);
    }
    if (o.mains_hz > 0) pump_line(2 * o.mains_hz, "2×сети", LINE_MAINS);
    for (auto &l : other) o.lines.push_back(l);
    std::sort(o.lines.begin(), o.lines.end(), [](const Line &a, const Line &b) { return a.hz < b.hz; });

    // ---------- pump figures without the other machines ----------
    for (int a = 0; a < 3; ++a) {
        if (!in.e[a]) continue;
        dsp::Band b = dsp::band_metrics(in.e[a], nb, df, in.f_lo, in.f_hi, in.hf_lo, in.enbw, o.skip.data());
        o.v_pump[a] = b.v_rms_mms;
        if (a == in.head) {
            o.peak_hz = b.peak_hz;
            o.peak_v = b.peak_v_mms;
        }
    }
    // A "peak" in plain noise (a machine at rest, a quiet table) wanders from
    // one result to the next: name it only when it stands out of its neighbours.
    if (o.peak_hz > 0 && in.e[in.head]) {
        float a = sp.amp(o.peak_hz, 1, in.head), fl = sp.floor_at(o.peak_hz, in.head);
        if (a < PEAK_SNR * fl) o.peak_hz = o.peak_v = 0;
    }
    // Two near-equal lines (1x and 6x of a compressor) take turns at the top:
    // the peak shown changes only when another line is clearly higher (15 %)
    // three results in a row, or when the held line is gone.
    if (in.e[in.head]) {
        const int h = in.head;
        bool held = peak_ > df && peak_ < in.f_hi && sp.amp(peak_, 1, h) >= PEAK_SNR * sp.floor_at(peak_, h);
        bool same = o.peak_hz > 0 && std::fabs(o.peak_hz - peak_) <= 2 * df;
        if (!held || same) {
            peak_ = o.peak_hz;   // nothing held, or the same line
            peak_n_ = 0;
        } else {
            float held_v = sp.amp(peak_, 1, h) * dsp::G_MM / (2 * dsp::PI * peak_);
            if (o.peak_hz > 0 && o.peak_v > 1.15f * held_v) {
                if (std::fabs(o.peak_hz - peak_cand_) <= 2 * df) ++peak_n_;
                else { peak_cand_ = o.peak_hz; peak_n_ = 1; }
                if (peak_n_ >= 3) { peak_ = o.peak_hz; peak_n_ = 0; }
            } else {
                peak_n_ = 0;
            }
            if (peak_ != o.peak_hz) {
                o.peak_hz = peak_;
                o.peak_v = held_v;
            }
        }
    }
    return o;
}
}  // namespace machine
