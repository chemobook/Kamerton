#include "dsp.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>

namespace dsp {

void Analyzer::configure(int n, float rate, float f_lo, float f_hi, float hf_lo, float max_hz, int averages) {
    bool resize = n != n_ || !ready_;
    ready_ = !resize;   // an out-of-memory throw below must not leave half-sized arrays in use
    n_ = n;
    rate_ = rate;
    f_lo_ = f_lo;
    f_hi_ = f_hi;
    hf_lo_ = hf_lo;
    max_hz_ = max_hz;
    averages_ = std::max(1, std::min(averages, KMAX));
    f_hi_eff_ = std::min({f_hi_, max_hz_, 0.5f * rate_ * 0.95f});
    if (!resize) return;
    win_.resize(n);
    re_.resize(n);
    im_.resize(n);
    cos_.resize(n / 2);
    sin_.resize(n / 2);
    rev_.resize(n);
    double ws = 0, wq = 0;
    for (int i = 0; i < n; ++i) {
        win_[i] = float(0.5 - 0.5 * std::cos(2 * M_PI * i / n));   // periodic Hann
        ws += win_[i];
        wq += double(win_[i]) * win_[i];
    }
    win_sum_ = float(ws);
    win_sq_ = float(wq);
    enbw_ = float(n * wq / (ws * ws));
    for (int i = 0; i < n / 2; ++i) {
        cos_[i] = float(std::cos(2 * M_PI * i / n));
        sin_[i] = float(-std::sin(2 * M_PI * i / n));
    }
    int bits = 0;
    while ((1 << bits) < n) ++bits;
    for (int i = 0; i < n; ++i) {
        int r = 0;
        for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
        rev_[i] = r;
    }
    for (auto &p : pow_) p.assign(bins(), 0.0f);
    ready_ = true;
    // Coherence buffers are sized lazily, but a size change frees them.
    for (int a = 0; a < 3; ++a) {
        rre_[a].clear(); rim_[a].clear(); yre_[a].clear(); yim_[a].clear();
        syy_[a].clear(); srr_[a].clear(); srr_re_[a].clear(); srr_im_[a].clear();
        for (int b = 0; b < 3; ++b) { sry_re_[a][b].clear(); sry_im_[a][b].clear(); }
    }
    reset();
}

void Analyzer::reset() {
    blocks_ = ref_blocks_ = 0;
    blk_count_ = blk_pos_ = 0;
    for (auto &p : pow_) std::fill(p.begin(), p.end(), 0.0f);
    for (int a = 0; a < 3; ++a) m_[a] = AxisMetrics();
}

// Twiddles for the stand-alone FFT: cos(2 pi i / n), i < n/2, computed once in double and kept as floats for the last size used
// (2 KB for 1024 points; the sine is the same table shifted by a quarter turn). The old version called cosf/sinf in the innermost
// loop, about 5000 times for 1024 points. Two sizes in turn rebuild the table; a caller holding the old one keeps it alive.
namespace {
std::mutex s_tw_mu;
std::shared_ptr<const std::vector<float>> s_tw;   // size n/2, for s_tw_n
int s_tw_n = 0;

std::shared_ptr<const std::vector<float>> twiddles(int n) {
    std::lock_guard<std::mutex> l(s_tw_mu);
    if (s_tw_n != n || !s_tw) {
        auto t = std::make_shared<std::vector<float>>(n / 2);
        for (int i = 0; i < n / 2; ++i) (*t)[i] = float(std::cos(2 * M_PI * i / n));
        s_tw = t, s_tw_n = n;
    }
    return s_tw;
}
}  // namespace

void fft_prepare(int n) { twiddles(n); }

// Stand-alone radix-2 FFT (the sound level meter, tests).
void fft(float *re, float *im, int n) {
    auto tw = twiddles(n);
    const float *c = tw->data();
    const int q = n / 4;
    // bit-reversal permutation without a table
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (int len = 2, step = n / 2; len <= n; len <<= 1, step >>= 1) {
        const int half = len / 2;
        for (int i = 0; i < n; i += len) {
            for (int j = 0; j < half; ++j) {
                const int k = j * step;                      // angle 2 pi k / n, k < n/2
                const float cc = c[k], ss = -(k <= q ? c[q - k] : c[k - q]);   // sin(x) = cos(quarter turn - x), and = cos(x - quarter turn) past it
                int a = i + j, b = a + half;
                float tr = re[b] * cc - im[b] * ss, ti = re[b] * ss + im[b] * cc;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr; im[a] += ti;
            }
        }
    }
}

// Mean removed, Hann window, FFT of one axis into re/im (n values).
void Analyzer::transform(const float *xyz, int a, float *re, float *im) {
    const int n = n_;
    double mean = 0;
    for (int i = 0; i < n; ++i) mean += xyz[i * 3 + a];
    float mf = float(mean / n);
    for (int i = 0; i < n; ++i) {
        re[rev_[i]] = (xyz[i * 3 + a] - mf) * win_[i];
        im[rev_[i]] = 0;
    }
    for (int len = 2, step = n / 2; len <= n; len <<= 1, step >>= 1) {
        int half = len / 2;
        for (int i = 0; i < n; i += len) {
            for (int j = 0; j < half; ++j) {
                float c = cos_[j * step], s = sin_[j * step];
                int p = i + j, q = p + half;
                float tr = re[q] * c - im[q] * s, ti = re[q] * s + im[q] * c;
                re[q] = re[p] - tr; im[q] = im[p] - ti;
                re[p] += tr; im[p] += ti;
            }
        }
    }
}

void Analyzer::add_block(const float *xyz, const float *ref) {
    const int n = n_, nb = bins();
    // Exponential averaging of power: alpha = 1/averages, but a plain mean
    // until that many blocks are in (fast start after a reset).
    ++blocks_;
    float alpha = 1.0f / float(std::min(blocks_, averages_));
    // Time-domain moments of this block, in double: in a quiet machine the
    // signal is a few mg and m4 ~ 1e-10 g^4.
    for (int a = 0; a < 3; ++a) {
        double mean = 0;
        for (int i = 0; i < n; ++i) mean += xyz[i * 3 + a];
        mean /= n;
        double s2 = 0, s4 = 0, pk = 0;
        for (int i = 0; i < n; ++i) {
            double v = xyz[i * 3 + a] - mean, v2 = v * v;
            s2 += v2;
            s4 += v2 * v2;
            pk = std::max(pk, std::fabs(v));
        }
        double m2 = s2 / n, m4 = s4 / n;
        blk_m2_[a][blk_pos_] = m2;
        blk_ku_[a][blk_pos_] = m2 > 1e-14 ? m4 / (m2 * m2) : 0;
        m_[a].a_peak_g = float(pk);                     // peak of the latest block
    }
    blk_pos_ = (blk_pos_ + 1) % KMAX;
    blk_count_ = std::min(blk_count_ + 1, KMAX);

    const bool coh = ref != nullptr;
    if (coh && yre_[0].size() != size_t(n)) {
        for (int a = 0; a < 3; ++a) {
            rre_[a].assign(n, 0); rim_[a].assign(n, 0); yre_[a].assign(n, 0); yim_[a].assign(n, 0);
            syy_[a].assign(nb, 0); srr_[a].assign(nb, 0); srr_re_[a].assign(nb, 0); srr_im_[a].assign(nb, 0);
            for (int b = 0; b < 3; ++b) { sry_re_[a][b].assign(nb, 0); sry_im_[a][b].assign(nb, 0); }
        }
        ref_blocks_ = 0;
    }
    for (int a = 0; a < 3; ++a) {
        float *re = coh ? yre_[a].data() : re_.data(), *im = coh ? yim_[a].data() : im_.data();
        transform(xyz, a, re, im);
        auto &pw = pow_[a];
        for (int k = 0; k < nb; ++k) pw[k] += alpha * (re[k] * re[k] + im[k] * im[k] - pw[k]);
    }
    if (coh) {
        for (int b = 0; b < 3; ++b) transform(ref, b, rre_[b].data(), rim_[b].data());
        // Coherence needs more averages than the spectrum: the estimate of
        // gamma^2 from K blocks is biased up by about (inputs / K).
        ++ref_blocks_;
        int kc = std::max(16, averages_);
        float ac = 1.0f / float(std::min(ref_blocks_, kc));
        for (int k = 0; k < nb; ++k) {
            float r0 = rre_[0][k], i0 = rim_[0][k], r1 = rre_[1][k], i1 = rim_[1][k], r2 = rre_[2][k], i2 = rim_[2][k];
            srr_[0][k] += ac * (r0 * r0 + i0 * i0 - srr_[0][k]);
            srr_[1][k] += ac * (r1 * r1 + i1 * i1 - srr_[1][k]);
            srr_[2][k] += ac * (r2 * r2 + i2 * i2 - srr_[2][k]);
            // conj(R_p) * R_q for (0,1), (0,2), (1,2)
            const int P[3] = {0, 0, 1}, Q[3] = {1, 2, 2};
            for (int c = 0; c < 3; ++c) {
                float pr = rre_[P[c]][k], pi = rim_[P[c]][k], qr = rre_[Q[c]][k], qi = rim_[Q[c]][k];
                srr_re_[c][k] += ac * (pr * qr + pi * qi - srr_re_[c][k]);
                srr_im_[c][k] += ac * (pr * qi - pi * qr - srr_im_[c][k]);
            }
            for (int a = 0; a < 3; ++a) {
                float yr = yre_[a][k], yi = yim_[a][k];
                syy_[a][k] += ac * (yr * yr + yi * yi - syy_[a][k]);
                for (int b = 0; b < 3; ++b) {
                    float br = rre_[b][k], bi = rim_[b][k];
                    sry_re_[b][a][k] += ac * (br * yr + bi * yi - sry_re_[b][a][k]);
                    sry_im_[b][a][k] += ac * (br * yi - bi * yr - sry_im_[b][a][k]);
                }
            }
        }
    }
    for (int a = 0; a < 3; ++a) compute_metrics(a);
}

Band band_metrics(const float *e, int bins, float df, float f_lo, float f_hi, float hf_lo, float enbw,
                  const uint8_t *skip) {
    Band out;
    double v2 = 0, hf2 = 0;
    float best = 0;
    int best_k = -1;
    for (int k = 1; k < bins - 1; ++k) {
        if (skip && skip[k]) continue;
        float f = k * df;
        if (f > f_hi) break;
        float p = e[k];
        if (f >= f_lo) {
            float w = G_MM / (2 * PI * f);
            v2 += double(p) * w * w;                       // (mm/s)^2
            // Line height (RMS) for the peak search, velocity.
            float line = std::sqrt(p * enbw) * w;
            if (line > best && e[k] >= e[k - 1] && e[k] >= e[k + 1]) { best = line; best_k = k; }
        }
        if (f >= hf_lo) hf2 += p;
    }
    if (best_k > 0) {
        // Parabolic interpolation on the three log-magnitudes around the peak.
        float l = std::log(e[best_k - 1] + 1e-30f), c = std::log(e[best_k] + 1e-30f), r = std::log(e[best_k + 1] + 1e-30f);
        float den = l - 2 * c + r;
        float d = std::fabs(den) > 1e-12f ? 0.5f * (l - r) / den : 0;
        d = std::max(-0.5f, std::min(0.5f, d));
        out.peak_hz = (best_k + d) * df;
    }
    out.v_rms_mms = float(std::sqrt(v2));
    out.hf_rms_g = float(std::sqrt(hf2));
    out.peak_v_mms = best;
    return out;
}

void Analyzer::compute_metrics(int a) {
    AxisMetrics &m = m_[a];
    double m2 = 0, ku = 0;
    int cnt = std::min(blk_count_, averages_);
    for (int i = 0; i < cnt; ++i) {
        int j = (blk_pos_ - 1 - i + KMAX) % KMAX;
        m2 += blk_m2_[a][j];
        ku += blk_ku_[a][j];
    }
    if (cnt) { m2 /= cnt; ku /= cnt; }
    m.a_rms_g = float(std::sqrt(m2));
    m.crest = m.a_rms_g > 1e-9f ? m.a_peak_g / m.a_rms_g : 0;
    m.kurtosis = float(ku);
    std::vector<float> &e = re_;              // scratch (n >= bins)
    energy(a, e.data());
    Band b = band_metrics(e.data(), bins(), df(), f_lo_, f_hi_eff_, hf_lo_, enbw_);
    m.v_rms_mms = b.v_rms_mms;
    m.hf_rms_g = b.hf_rms_g;
    m.peak_hz = b.peak_hz;
    m.peak_v_mms = b.peak_v_mms;
}

// One-sided energy per bin, window-corrected (Parseval):
//   mean(x^2) = sum_k 2|X_k|^2 / (N * sum w^2)   (k = 1 .. N/2-1)
void Analyzer::energy(int i, float *out) const {
    const auto &pw = pow_[i];
    const float k = 2.0f / (float(n_) * win_sq_);
    for (int b = 0; b < bins(); ++b) out[b] = pw[b] * k;
    out[0] = 0;
}

void Analyzer::spectrum(int i, float *out) const {
    const auto &pw = pow_[i];
    const float k = 1.41421356f / win_sum_;   // |X| -> RMS amplitude of a line
    for (int b = 0; b < bins(); ++b) out[b] = std::sqrt(pw[b]) * k;
    out[0] = 0;
}

// gamma^2(k) = S_yr Srr^-1 S_ry / S_yy  (multiple coherence, 3 reference axes).
void Analyzer::coherence_bins(int a, float *g) const {
    const int nb = bins();
    if (!ref_blocks_) {
        std::fill(g, g + nb, 0.0f);
        return;
    }
    // Bias of the estimate with K independent averages and p = 3 inputs is
    // about p/K; exponential averaging with weight 1/kc ~ (2kc-1) blocks,
    // 50 % overlap of Hann blocks ~ 0.7 independent each.
    int kc = std::max(16, averages_);
    double keff = std::min<double>(ref_blocks_, 2.0 * kc - 1) * 0.7;
    double bias = std::min(0.9, 3.0 / std::max(1.0, keff));
    for (int k = 0; k < nb; ++k) {
        // Hermitian 3x3: diag d0 d1 d2, off c01 c02 c12 (complex), regularised.
        double d0 = srr_[0][k], d1 = srr_[1][k], d2 = srr_[2][k];
        double eps = 1e-4 * (d0 + d1 + d2) + 1e-30;
        d0 += eps; d1 += eps; d2 += eps;
        double ar = srr_re_[0][k], ai = srr_im_[0][k];   // c01
        double br = srr_re_[1][k], bi = srr_im_[1][k];   // c02
        double cr = srr_re_[2][k], ci = srr_im_[2][k];   // c12
        // Inverse via adjugate. M = [[d0, a, b], [a*, d1, c], [b*, c*, d2]]
        // cofactors (Hermitian result):
        double i00 = d1 * d2 - (cr * cr + ci * ci);
        double i11 = d0 * d2 - (br * br + bi * bi);
        double i22 = d0 * d1 - (ar * ar + ai * ai);
        // i01 = -(a*d2 - b*c*)   ; c* = (cr, -ci)
        double t_r = br * cr + bi * ci, t_i = bi * cr - br * ci;          // b * conj(c)
        double i01r = -(ar * d2 - t_r), i01i = -(ai * d2 - t_i);
        // i02 = a*c - b*d1
        double u_r = ar * cr - ai * ci, u_i = ar * ci + ai * cr;          // a * c
        double i02r = u_r - br * d1, i02i = u_i - bi * d1;
        // i12 = -(d0*c - conj(a)*b)
        double v_r = ar * br + ai * bi, v_i = ar * bi - ai * br;          // conj(a) * b
        double i12r = -(d0 * cr - v_r), i12i = -(d0 * ci - v_i);
        // det = d0 d1 d2 + 2 Re(a c conj(b)) - d0|c|^2 - d1|b|^2 - d2|a|^2
        double det = d0 * d1 * d2 + 2 * ((ar * cr - ai * ci) * br + (ar * ci + ai * cr) * bi) - d0 * (cr * cr + ci * ci) -
              d1 * (br * br + bi * bi) - d2 * (ar * ar + ai * ai);
        if (!(det > 0)) { g[k] = 0; continue; }
        // x = S_ry (vector over b), quadratic form x^H Inv x (real).
        double xr[3], xi[3];
        for (int b = 0; b < 3; ++b) { xr[b] = sry_re_[b][a][k]; xi[b] = sry_im_[b][a][k]; }
        auto mag = [&](int p) { return xr[p] * xr[p] + xi[p] * xi[p]; };
        // Re( conj(x_p) * I_pq * x_q ), Inv(p,q) = I_pq (row p, col q); I_qp = conj(I_pq).
        auto cross = [&](int p, int q, double Ir, double Ii) {
            // conj(x_p) * (Ir + i Ii) * x_q
            double pr = xr[p], pi = -xi[p];
            double mr = pr * Ir - pi * Ii, mi = pr * Ii + pi * Ir;
            return mr * xr[q] - mi * xi[q];
        };
        double q = i00 * mag(0) + i11 * mag(1) + i22 * mag(2) +
                   2 * (cross(0, 1, i01r, i01i) + cross(0, 2, i02r, i02i) + cross(1, 2, i12r, i12i));
        double gam = q / det / std::max(1e-30, double(syy_[a][k]));
        gam = std::max(0.0, std::min(1.0, gam));
        gam = std::max(0.0, (gam - bias) / (1.0 - bias));
        g[k] = float(gam);
    }
}

void Analyzer::coherence(int i, float *out) const { coherence_bins(i, out); }

void Analyzer::cleaned_energy(int i, float *out) const {
    std::vector<float> g(bins());
    coherence_bins(i, g.data());
    energy(i, out);
    for (int k = 0; k < bins(); ++k) out[k] *= 1.0f - g[k];
}

void resample3(const float *src, int src_frames, double pos0, double step, float *dst, int n) {
    for (int j = 0; j < n; ++j) {
        double p = pos0 + j * step;
        int i = int(std::floor(p));
        float t = float(p - i);
        int i0 = std::max(0, i - 1), i1 = std::max(0, std::min(src_frames - 1, i)),
            i2 = std::min(src_frames - 1, i + 1), i3 = std::min(src_frames - 1, i + 2);
        float t2 = t * t, t3 = t2 * t;
        float c0 = -0.5f * t3 + t2 - 0.5f * t, c1 = 1.5f * t3 - 2.5f * t2 + 1, c2 = -1.5f * t3 + 2 * t2 + 0.5f * t,
              c3 = 0.5f * t3 - 0.5f * t2;
        for (int a = 0; a < 3; ++a)
            dst[j * 3 + a] = c0 * src[i0 * 3 + a] + c1 * src[i1 * 3 + a] + c2 * src[i2 * 3 + a] + c3 * src[i3 * 3 + a];
    }
}
}  // namespace dsp
