#pragma once
// Vibration math, plain C++ (no ESP-IDF), so it can be tested on a computer:
//   tools/test_dsp.cpp feeds known signals and checks the numbers.
//
// For each block of N frames (3 axes, g):
//   * remove the mean (gravity), Hann window, FFT;
//   * power spectrum, exponentially averaged over `averages` blocks;
//   * velocity RMS (mm/s) in [f_lo, f_hi] by integrating in the frequency
//     domain: V(f) = A(f) / (2*pi*f)  - the ISO 10816 / 20816 quantity;
//   * acceleration RMS, peak, crest factor, kurtosis (time domain, whole band);
//     kurtosis is computed per block (in double) and the last `averages`
//     block values are averaged, so one knock does not poison it for minutes;
//   * "HF" acceleration RMS above hf_lo: rises early with bearing damage;
//   * the strongest line of the velocity spectrum.
// Optional second ("reference") sensor, already resampled to the same time
// grid: cross-spectra and multiple coherence gamma^2 of each main axis with
// the three reference axes; cleaned spectrum = main * (1 - gamma^2).
#include <cstdint>
#include <vector>

namespace dsp {

constexpr float PI = 3.14159265358979f;
constexpr float G_MM = 9806.65f;         // mm/s^2 per g

struct AxisMetrics {
    float a_rms_g = 0;      // acceleration RMS, whole band (DC removed)
    float a_peak_g = 0;     // max |a| in the block
    float crest = 0;        // peak / RMS
    float kurtosis = 0;     // 3 = Gaussian; > 4..5 hints at impacts (bearings)
    float v_rms_mms = 0;    // velocity RMS in the band, mm/s
    float hf_rms_g = 0;     // acceleration RMS above hf_lo
    float peak_hz = 0;      // strongest line of the velocity spectrum
    float peak_v_mms = 0;   // its RMS amplitude, mm/s
};

void fft(float *re, float *im, int n);   // in place, radix-2, n = power of two
void fft_prepare(int n);                 // builds the table for n now (so that the first fft() allocates nothing)

// Band metrics of one spectrum given as energy per bin (g^2, energy-correct:
// sum over all bins = mean square). skip[k] != 0 leaves bin k out (lines of
// other machines). enbw: equivalent noise bandwidth of the window in bins
// (Hann 1.5) - turns bin energy into the RMS height of a line.
struct Band {
    float v_rms_mms = 0, hf_rms_g = 0, peak_hz = 0, peak_v_mms = 0;
};
Band band_metrics(const float *e, int bins, float df, float f_lo, float f_hi, float hf_lo, float enbw,
                  const uint8_t *skip = nullptr);

// Cubic (Catmull-Rom) resampling of an interleaved 3-axis signal:
// dst[j] = src at fractional frame position pos0 + j*step. The caller makes
// sure that floor(pos0)-1 .. ceil(pos0 + (n-1)*step)+2 are inside src.
void resample3(const float *src, int src_frames, double pos0, double step, float *dst, int n);

class Analyzer {
public:
    // f_hi is clipped to max_hz (what the sensor really sees).
    void configure(int n, float rate, float f_lo, float f_hi, float hf_lo, float max_hz, int averages);
    void reset();                        // forget the averaged spectrum
    // n frames, interleaved x,y,z in g. ref: the reference sensor on the same
    // time grid (or nullptr): enables coherence.
    void add_block(const float *xyz, const float *ref = nullptr);

    int n() const { return n_; }
    int bins() const { return n_ / 2 + 1; }
    float rate() const { return rate_; }
    float df() const { return rate_ / n_; }
    float f_lo() const { return f_lo_; }
    float f_hi() const { return f_hi_eff_; }
    float hf_lo() const { return hf_lo_; }
    float enbw() const { return enbw_; }
    int blocks() const { return blocks_; }
    const AxisMetrics &axis(int i) const { return m_[i]; }
    // Averaged energy per bin, g^2 (sum = mean square of the axis).
    void energy(int i, float *out) const;
    // Spectrum line amplitudes (RMS, g) of axis i, length bins().
    // A pure sine of RMS value a shows a peak of height ~a.
    void spectrum(int i, float *out) const;

    // Coherence (only after blocks with a reference).
    bool has_ref() const { return ref_blocks_ > 0; }
    int ref_blocks() const { return ref_blocks_; }
    // Multiple coherence of main axis i with the reference axes, 0..1,
    // corrected for the bias of few averages.
    void coherence(int i, float *out) const;
    // Energy per bin of axis i with the coherent part removed: e * (1 - gamma^2).
    void cleaned_energy(int i, float *out) const;

private:
    void compute_metrics(int axis);
    void transform(const float *xyz, int axis, float *re, float *im);   // windowed FFT
    void coherence_bins(int i, float *gamma) const;

    int n_ = 0, averages_ = 1, blocks_ = 0, ref_blocks_ = 0;

    bool ready_ = false;
    float rate_ = 1600, f_lo_ = 10, f_hi_ = 1000, hf_lo_ = 300, max_hz_ = 800, f_hi_eff_ = 800;
    float win_sum_ = 0, win_sq_ = 0, enbw_ = 1.5f;
    std::vector<float> win_, re_, im_, cos_, sin_;
    std::vector<int> rev_;
    std::vector<float> pow_[3];          // averaged |X_k|^2
    AxisMetrics m_[3];
    // Per-block time-domain moments of the last `averages` blocks (ring).
    static constexpr int KMAX = 32;
    double blk_m2_[3][KMAX] = {}, blk_ku_[3][KMAX] = {};
    int blk_count_ = 0, blk_pos_ = 0;
    // Cross-spectral averages for coherence (allocated on first use).
    std::vector<float> rre_[3], rim_[3];         // FFT of the reference axes (scratch)
    std::vector<float> yre_[3], yim_[3];         // FFT of the main axes (scratch)
    std::vector<float> syy_[3];                  // main auto-spectra (coherence averaging)
    std::vector<float> srr_[3];                  // reference auto-spectra (diagonal)
    std::vector<float> srr_re_[3], srr_im_[3];   // reference cross: 01, 02, 12
    std::vector<float> sry_re_[3][3], sry_im_[3][3];   // [ref b][main a] = conj(R_b) * Y_a
};

}  // namespace dsp
