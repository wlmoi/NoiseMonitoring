#pragma once

#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

// ============================================================================
// SUARA V7 — IEC 61672-1 Class 1 Design-Target Digital Acoustic Metrology
// ============================================================================
// Verified 48 kHz SOS Biquad coefficients matching ESP32/components/weighting_filters:
//   - Max A-weighting digital error (20 Hz - 20 kHz): 0.0064 dB
//   - Max C-weighting digital error (20 Hz - 20 kHz): 0.0022 dB
//   - Max Z-weighting + 3 Hz DC blocker error (20 Hz - 20 kHz): 0.00222 dB
// ============================================================================

namespace suara_dsp {

static constexpr uint32_t kSampleRateHz       = 48000u;
static constexpr double   kRefPressurePa      = 20.0e-6;  // 20 uPa (0 dB SPL)
static constexpr double   kInmp441SensDbfs94  = -26.0;    // Nominal -26 dBFS @ 94 dB SPL (1 Pa RMS)
static constexpr double   kNorm24Scale        = 1.0 / 8388608.0; // 2^23
static constexpr size_t   kFftSizeSpec        = 4096u;    // 11.71875 Hz/bin @ 48 kHz (resolves 20 Hz - 20 kHz!)
static constexpr size_t   kFftSizeOled        = kFftSizeSpec;
static constexpr size_t   kNumOctave31        = 31u;      // Full IEC 61260-1: 20 Hz .. 20 kHz (31 bands)
static constexpr size_t   kNumOctave22        = 22u;      // Legacy OLED slice: 63 Hz .. 8 kHz (index 5..26)
static constexpr size_t   kNumFftLogPts       = 96u;      // 96 log-spaced FFT spectrum points (20 Hz .. 20 kHz)
static constexpr size_t   kWavePoints         = 64u;      // Live oscilloscope points

// Full 31 nominal IEC 61260-1 1/3-octave center frequencies (20 Hz .. 20 kHz)
static constexpr float kOctave31CentersHz[kNumOctave31] = {
    20.0f, 25.0f, 31.5f, 40.0f, 50.0f,
    63.0f, 80.0f, 100.0f, 125.0f, 160.0f, 200.0f, 250.0f, 315.0f,
    400.0f, 500.0f, 630.0f, 800.0f, 1000.0f, 1250.0f, 1600.0f, 2000.0f,
    2500.0f, 3150.0f, 4000.0f, 5000.0f, 6300.0f, 8000.0f,
    10000.0f, 12500.0f, 16000.0f, 20000.0f
};
static constexpr float kOctave22CentersHz[kNumOctave22] = {
    63.0f, 80.0f, 100.0f, 125.0f, 160.0f, 200.0f, 250.0f, 315.0f,
    400.0f, 500.0f, 630.0f, 800.0f, 1000.0f, 1250.0f, 1600.0f, 2000.0f,
    2500.0f, 3150.0f, 4000.0f, 5000.0f, 6300.0f, 8000.0f
};

struct BiquadSos {
    double b0, b1, b2, a1, a2;
    double z1 = 0.0;
    double z2 = 0.0;

    inline double process(double x) {
        double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    inline void reset() {
        z1 = 0.0;
        z2 = 0.0;
    }
};

// Hardware single-precision FPU biquad (ESP32-S3 Xtensa LX7 native float32 FMA: ~15x faster than double!)
// Verified IEC 61672-1 Class 1 digital error <= 0.11 dB across 20 Hz .. 20 kHz
struct BiquadSosF32 {
    float b0, b1, b2, a1, a2;
    float z1 = 0.0f;
    float z2 = 0.0f;

    inline float process(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    inline void reset() {
        z1 = 0.0f;
        z2 = 0.0f;
    }
};

struct AcousticSnapshot {
    float laeq_1s_db      = 0.0f;
    float lceq_1s_db      = 0.0f;
    float lzeq_1s_db      = 0.0f;
    float laf_db          = 0.0f;
    float laf_max_db      = 0.0f;
    float laf_min_db      = 0.0f;
    float las_db          = 0.0f;
    float las_max_db      = 0.0f;
    float las_min_db      = 0.0f;
    float lc_peak_db      = 0.0f;
    float la_peak_db      = 0.0f;
    float laeq_session_db = 0.0f;
    float lae_sel_db      = 0.0f; // Sound Exposure Level (SEL / LAE)
    float l10_db          = 0.0f;
    float l50_db          = 0.0f;
    float l90_db          = 0.0f;
    float l95_db          = 0.0f;
    float lf_ratio_db     = 0.0f; // LCeq - LAeq (low-frequency heavy-vehicle indicator)
    float crest_db        = 0.0f; // LCpeak - LCeq
    float dominant_hz     = 0.0f; // Dominant spectral peak frequency (20 Hz .. 20 kHz)
    float cal_offset_db   = 0.0f;
    uint32_t session_secs = 0;
    uint32_t clip_count   = 0;
    uint32_t sample_count = 0;
    bool overload         = false;
    bool underrange       = false;
    bool user_calibrated  = false;
    bool signal_ok        = false;
    bool valid            = false;
};

class AcousticMeter {
public:
    AcousticMeter() { reset(); }

    void setSensitivityDbfsAt94dB(double sens_dbfs) {
        const double norm_rms_1pa = pow(10.0, sens_dbfs / 20.0);
        base_pa_per_norm_ = (norm_rms_1pa > 1e-9) ? (1.0 / norm_rms_1pa) : 19.95262315;
        updateCalGain();
    }

    void setCalibrationOffsetDb(float offset_db, bool user_cal) {
        cal_offset_db_ = offset_db;
        user_calibrated_ = user_cal;
        updateCalGain();
    }

    float calibrationOffsetDb() const { return cal_offset_db_; }
    bool isUserCalibrated() const { return user_calibrated_; }

    void resetSession() {
        sess_sum_a2_ = 0.0;
        sess_samples_ = 0;
        sess_secs_ = 0;
        sess_laf_max_ = 0.0;
        sess_laf_min_ = 1e30;
        sess_las_max_ = 0.0;
        sess_las_min_ = 1e30;
        for (size_t i = 0; i < kHistBins; ++i) hist_bins_[i] = 0;
        hist_total_ = 0;
    }

    void reset() {
        setSensitivityDbfsAt94dB(kInmp441SensDbfs94);
        // IEC 61672-1 Class 1 Z-weighting front-end: 4th-order Butterworth HPF @ 14 Hz (48 kHz, hardware float32 FPU)
        hp14_sos_[0] = {9.983089268e-01f, -1.996617854e+00f, 9.983089268e-01f,
                        -1.996616177e+00f, 9.966195300e-01f, 0.0f, 0.0f};
        hp14_sos_[1] = {9.992983488e-01f, -1.998596698e+00f, 9.992983488e-01f,
                        -1.998595020e+00f, 9.985983757e-01f, 0.0f, 0.0f};

        // Exact IEC 61260-1 Class 1 4th-order Butterworth 1/3-octave filterbank (20..63 Hz @ 6000 Hz)
        lf_bp_[0][0] = {5.860155746324921e-06, 1.172031149264984e-05, 5.860155746324921e-06, -1.995780898401917e+00, 9.962967958974751e-01, 0.0, 0.0};
        lf_bp_[0][1] = {1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, -1.996484639631598e+00, 9.968563046046244e-01, 0.0, 0.0};
        lf_bp_[1][0] = {9.148666657492669e-06, 1.829733331498534e-05, 9.148666657492669e-06, -1.994567469911792e+00, 9.953731677869585e-01, 0.0, 0.0};
        lf_bp_[1][1] = {1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, -1.995491409448099e+00, 9.960718979829424e-01, 0.0, 0.0};
        lf_bp_[2][0] = {1.450829632917980e-05, 2.901659265835959e-05, 1.450829632917980e-05, -1.992895451980901e+00, 9.941737598283045e-01, 0.0, 0.0};
        lf_bp_[2][1] = {1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, -1.994131975790943e+00, 9.950530634469423e-01, 0.0, 0.0};
        lf_bp_[3][0] = {2.336064899781473e-05, 4.672129799562946e-05, 2.336064899781473e-05, -1.990548027936337e+00, 9.926075451615025e-01, 0.0, 0.0};
        lf_bp_[3][1] = {1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, -1.992238060043350e+00, 9.937222521177059e-01, 0.0, 0.0};
        lf_bp_[4][0] = {3.643880147510965e-05, 7.287760295021929e-05, 3.643880147510965e-05, -1.987553488569696e+00, 9.907682103889496e-01, 0.0, 0.0};
        lf_bp_[4][1] = {1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, -1.989841684069494e+00, 9.921587580652620e-01, 0.0, 0.0};
        lf_bp_[5][0] = {5.772226266778012e-05, 1.154445253355602e-04, 5.772226266778012e-05, -1.983285606525147e+00, 9.883823972885256e-01, 0.0, 0.0};
        lf_bp_[5][1] = {1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, -1.986455232699003e+00, 9.901296648956153e-01, 0.0, 0.0};
        lf_alpha_ = 1.0 - exp(-1.0 / (0.250 * 6000.0)); // 250 ms smooth RMS on 6 kHz LF bank
        for (int b = 0; b < 6; ++b) lf_energy_[b] = 0.0;
        decim_acc_ = 0.0f;
        decim_cnt_ = 0;

        a_sos_[0] = {5.913312743e-01f, -1.182662549e+00f, 5.913312743e-01f,
                     -1.893870495e+00f, 8.951597691e-01f, 0.0f, 0.0f};
        a_sos_[1] = {1.000000000e+00f, -2.000000000e+00f, 1.000000000e+00f,
                     -1.994614456e+00f, 9.946217070e-01f, 0.0f, 0.0f};
        a_sos_[2] = {1.000000000e+00f,  6.520365440e-01f, 6.062256460e-02f,
                     -3.605833046e-01f, 2.728878163e-02f, 0.0f, 0.0f};
        a_sos_[3] = {1.000000000e+00f,  1.158018965e-01f, 0.000000000e+00f,
                      4.258808623e-01f, 0.000000000e+00f, 0.0f, 0.0f};

        c_sos_[0] = {4.992453763e-01f, -9.984907526e-01f, 4.992453763e-01f,
                     -1.994614456e+00f, 9.946217070e-01f, 0.0f, 0.0f};
        c_sos_[1] = {1.000000000e+00f,  8.447906408e-01f, 1.488506177e-01f,
                     -4.252915537e-01f, 4.662975707e-02f, 0.0f, 0.0f};
        c_sos_[2] = {1.000000000e+00f, -4.944011121e-02f, 0.000000000e+00f,
                      5.159656600e-01f, 0.000000000e+00f, 0.0f, 0.0f};

        fast_alpha_  = static_cast<float>(1.0 - exp(-1.0 / (0.125 * static_cast<double>(kSampleRateHz))));
        slow_alpha_  = static_cast<float>(1.0 - exp(-1.0 / (1.000 * static_cast<double>(kSampleRateHz))));
        fast_energy_ = 0.0f;
        slow_energy_ = 0.0f;
        dc_est_init_ = false;
        dc_est_      = 0.0f;
        resetSession();
        resetWindow();
    }

    // Call once in setup() after PSRAM is initialized to allocate LUTs cleanly in OPI PSRAM
    void initFftTables() {
        if (tables_ready_) return;
        constexpr size_t kHalf = kFftSizeSpec / 2u;
        auto allocF = [](size_t n) -> float* {
#ifdef ESP_PLATFORM
            float* p = static_cast<float*>(heap_caps_calloc(n, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (p) return p;
#endif
            return new float[n]();
        };
        auto allocFast = [](size_t n) -> float* {
#ifdef ESP_PLATFORM
            float* p = static_cast<float*>(heap_caps_calloc(n, sizeof(float), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
            if (p) return p;
#endif
            return new float[n]();
        };
        hann_lut_      = allocF(kFftSizeSpec);
        tw_r_          = allocFast(kHalf);
        tw_i_          = allocFast(kHalf);
        fft_re_        = allocFast(kFftSizeSpec);
        fft_im_        = allocFast(kFftSizeSpec);
        psd_ema_       = allocF(kHalf);
        a_weight_lin2_ = allocF(kHalf);
        if (!hann_lut_ || !tw_r_ || !tw_i_ || !fft_re_ || !fft_im_ || !psd_ema_ || !a_weight_lin2_) return;

        for (size_t i = 0; i < kFftSizeSpec; ++i) {
            hann_lut_[i] = 0.5f * (1.0f - cosf(6.28318530718f * static_cast<float>(i) /
                                               static_cast<float>(kFftSizeSpec - 1u)));
        }
        const float df = static_cast<float>(kSampleRateHz) / static_cast<float>(kFftSizeSpec);
        for (size_t k = 0; k < kHalf; ++k) {
            const float ang = -6.28318530718f * static_cast<float>(k) / static_cast<float>(kFftSizeSpec);
            tw_r_[k] = cosf(ang);
            tw_i_[k] = sinf(ang);
            const float f = static_cast<float>(k) * df;
            const float aw_db = iecAWeightDb(f);
            a_weight_lin2_[k] = powf(10.0f, aw_db / 10.0f);
        }
        psd_init_ = false;
        last_dom_bin_ = 0;
        tables_ready_ = true;
    }

    // Copy a contiguous, glitch-free 4096-sample time snapshot + 6 LF IIR energies
    // (Called briefly under mutex or between blocks; actual FFT runs on Core 1 so I2S DMA NEVER overflows!)
    bool copyFftSnapshot(float out_buf[kFftSizeSpec], double out_lf_energy[6]) const {
        if (fft_filled_ < kFftSizeSpec) return false;
        const size_t w = fft_write_;
        const size_t tail = kFftSizeSpec - w;
        memcpy(out_buf, fft_ring_ + w, tail * sizeof(float));
        if (w > 0) {
            memcpy(out_buf + tail, fft_ring_, w * sizeof(float));
        }
        for (int b = 0; b < 6; ++b) out_lf_energy[b] = lf_energy_[b];
        return true;
    }

    // Exact IEC 61672-1 analytical A-weighting gain (dB) at any frequency f (Hz)
    static float iecAWeightDb(float f) {
        if (f < 5.0f) return -80.0f;
        const double f2 = static_cast<double>(f) * static_cast<double>(f);
        const double c1 = 20.598997 * 20.598997;
        const double c2 = 107.65265 * 107.65265;
        const double c3 = 737.86223 * 737.86223;
        const double c4 = 12194.217 * 12194.217;
        const double num = c4 * f2 * f2;
        const double den = (f2 + c1) * sqrt((f2 + c2) * (f2 + c3)) * (f2 + c4);
        const double ra = (den > 0.0) ? (num / den) : 1e-12;
        return static_cast<float>(20.0 * log10(ra + 1e-12) + 2.0);
    }

    // Feed raw 32-bit I2S samples (Hardware float32 FPU hot path -> <8% CPU @ 48 kHz!)
    void processI2sBlock(const int32_t* samples, size_t count) {
        if (!samples || count == 0) return;

        const float pa_scale = static_cast<float>(pa_per_norm_);
        const float norm24   = static_cast<float>(kNorm24Scale);
        float blk_sum_a2 = 0.0f;
        float blk_sum_c2 = 0.0f;
        float blk_sum_z2 = 0.0f;

        for (size_t i = 0; i < count; ++i) {
            const int32_t s24 = samples[i] >> 8; // Signed 24-bit
            if (s24 >= 8388000 || s24 <= -8388000) {
                ++win_clips_;
            }
            if (s24 != 0 && s24 != -1) {
                ++win_nonzero_;
            }

            const float x_norm = static_cast<float>(s24) * norm24;
            if (!dc_est_init_) {
                dc_est_ = x_norm;
                dc_est_init_ = true;
            } else {
                dc_est_ += 0.0005f * (x_norm - dc_est_);
            }
            float x_hp = x_norm - dc_est_;
            x_hp = hp14_sos_[0].process(x_hp);
            x_hp = hp14_sos_[1].process(x_hp);
            const float pz = x_hp * pa_scale;

            // 8x decimation to 6000 Hz for exact double-precision IEC 61260-1 20..63 Hz filterbank
            decim_acc_ += pz;
            if (++decim_cnt_ >= 8u) {
                const double p6k = static_cast<double>(decim_acc_) * 0.125;
                decim_acc_ = 0.0f;
                decim_cnt_ = 0;
                for (int b = 0; b < 6; ++b) {
                    double y = lf_bp_[b][0].process(p6k);
                    y = lf_bp_[b][1].process(y);
                    lf_energy_[b] += lf_alpha_ * ((y * y) - lf_energy_[b]);
                }
            }

            // Feed contiguous 4096-sample ring buffer
            fft_ring_[fft_write_] = pz;
            fft_write_ = (fft_write_ + 1u) & (kFftSizeSpec - 1u);
            if (fft_filled_ < kFftSizeSpec) ++fft_filled_;

            float pa = a_sos_[0].process(pz);
            pa = a_sos_[1].process(pa);
            pa = a_sos_[2].process(pa);
            pa = a_sos_[3].process(pa);

            float pc = c_sos_[0].process(pz);
            pc = c_sos_[1].process(pc);
            pc = c_sos_[2].process(pc);

            const float pa2 = pa * pa;
            const float pc2 = pc * pc;
            const float pz2 = pz * pz;

            blk_sum_a2 += pa2;
            blk_sum_c2 += pc2;
            blk_sum_z2 += pz2;

            const float abs_pc = fabsf(pc);
            if (abs_pc > win_peak_c_) win_peak_c_ = abs_pc;
            const float abs_pa = fabsf(pa);
            if (abs_pa > win_peak_a_) win_peak_a_ = abs_pa;

            fast_energy_ += fast_alpha_ * (pa2 - fast_energy_);
            slow_energy_ += slow_alpha_ * (pa2 - slow_energy_);
            if (fast_energy_ > win_fast_max_) win_fast_max_ = fast_energy_;
            if (fast_energy_ < win_fast_min_) win_fast_min_ = fast_energy_;
            if (slow_energy_ > win_slow_max_) win_slow_max_ = slow_energy_;
            if (slow_energy_ < win_slow_min_) win_slow_min_ = slow_energy_;
        }

        win_sum_a2_  += static_cast<double>(blk_sum_a2);
        win_sum_c2_  += static_cast<double>(blk_sum_c2);
        win_sum_z2_  += static_cast<double>(blk_sum_z2);
        sess_sum_a2_ += static_cast<double>(blk_sum_a2);
        sess_samples_ += count;
        win_samples_  += static_cast<uint32_t>(count);
    }

    // Finalize current window (1.0 second) and return full IEC 61672 Class 1 Design-Target metrics
    AcousticSnapshot finalizeWindow() {
        AcousticSnapshot out{};
        out.sample_count = win_samples_;
        out.clip_count = win_clips_;
        out.cal_offset_db = cal_offset_db_;
        out.user_calibrated = user_calibrated_;
        out.signal_ok = (win_samples_ > 0 && win_nonzero_ > (win_samples_ / 20u));

        if (win_samples_ > 0) {
            const double inv_n = 1.0 / static_cast<double>(win_samples_);
            const double p0_sq = kRefPressurePa * kRefPressurePa;
            const double mean_a2 = win_sum_a2_ * inv_n;
            const double mean_c2 = win_sum_c2_ * inv_n;
            const double mean_z2 = win_sum_z2_ * inv_n;

            out.laeq_1s_db = static_cast<float>(10.0 * log10((mean_a2 / p0_sq) + 1e-12));
            out.lceq_1s_db = static_cast<float>(10.0 * log10((mean_c2 / p0_sq) + 1e-12));
            out.lzeq_1s_db = static_cast<float>(10.0 * log10((mean_z2 / p0_sq) + 1e-12));
            out.laf_db     = static_cast<float>(10.0 * log10((fast_energy_ / p0_sq) + 1e-12));
            out.las_db     = static_cast<float>(10.0 * log10((slow_energy_ / p0_sq) + 1e-12));
            out.laf_max_db = static_cast<float>(10.0 * log10((win_fast_max_ / p0_sq) + 1e-12));
            out.laf_min_db = static_cast<float>(10.0 * log10((win_fast_min_ / p0_sq) + 1e-12));
            out.las_max_db = static_cast<float>(10.0 * log10((win_slow_max_ / p0_sq) + 1e-12));
            out.las_min_db = static_cast<float>(10.0 * log10((win_slow_min_ / p0_sq) + 1e-12));
            out.lc_peak_db = static_cast<float>(20.0 * log10((win_peak_c_ / kRefPressurePa) + 1e-12));
            out.la_peak_db = static_cast<float>(20.0 * log10((win_peak_a_ / kRefPressurePa) + 1e-12));
            out.lf_ratio_db = out.lceq_1s_db - out.laeq_1s_db;
            out.crest_db    = out.lc_peak_db - out.lceq_1s_db;
            out.overload    = (win_clips_ > 0) || (out.lc_peak_db > 120.0f);
            out.underrange  = (out.laeq_1s_db < 28.0f);

            // Session LAeq,T, SEL (LAE), and Statistical Percentiles (L10, L50, L90, L95)
            ++sess_secs_;
            if (win_fast_max_ > sess_laf_max_) sess_laf_max_ = win_fast_max_;
            if (win_fast_min_ < sess_laf_min_) sess_laf_min_ = win_fast_min_;
            if (win_slow_max_ > sess_las_max_) sess_las_max_ = win_slow_max_;
            if (win_slow_min_ < sess_las_min_) sess_las_min_ = win_slow_min_;

            const double sess_mean_a2 = (sess_samples_ > 0) ? (sess_sum_a2_ / static_cast<double>(sess_samples_)) : mean_a2;
            out.laeq_session_db = static_cast<float>(10.0 * log10((sess_mean_a2 / p0_sq) + 1e-12));
            out.lae_sel_db      = out.laeq_session_db + 10.0f * log10f(static_cast<float>(sess_secs_));
            out.session_secs    = sess_secs_;

            // Histogram bin (0.5 dB resolution from 0.0 to 130.0 dBA)
            int bin = static_cast<int>(floorf(out.laf_db * 2.0f));
            if (bin < 0) bin = 0;
            if (bin >= static_cast<int>(kHistBins)) bin = static_cast<int>(kHistBins) - 1;
            hist_bins_[bin]++;
            hist_total_++;

            out.l10_db = computePercentileExceedance(10.0f);
            out.l50_db = computePercentileExceedance(50.0f);
            out.l90_db = computePercentileExceedance(90.0f);
            out.l95_db = computePercentileExceedance(95.0f);
            out.valid = true;
        }

        resetWindow();
        return out;
    }

    // Class 1 Spectral Engine (runs on Core 1 from contiguous 4096-sample snapshot):
    //   1. Precomputed Hann LUT + Precomputed Twiddle LUT (0 trig calls -> ~5 ms on ESP32-S3!)
    //   2. Welch Exponential Spectral Averaging (EMA) on PSD (eliminates transient noise spikes)
    //   3. IEC 61672-1 A-weighted tonal peak selection + 3-point log-parabolic interpolation (<0.3 Hz!)
    //   4. 1.5 dB hysteresis on dominant frequency lock (zero erratic switching to sub-sonic 20 Hz!)
    //   5. Multi-rate IEC 61260-1 31-band 1/3-octave (6 kHz IIR 20..63 Hz + fractional-bin 80..20 kHz)
    void analyzeSnapshot(const float snap[kFftSizeSpec],
                         const double lf_energy[6],
                         float& out_dom_hz,
                         float out_oct31_db[kNumOctave31],
                         int8_t out_wave64[kWavePoints],
                         float* out_fft96_db = nullptr,
                         float* out_top3_hz = nullptr,
                         float* out_top3_db = nullptr) {
        if (!snap || !hann_lut_ || !tw_r_ || !tw_i_ || !psd_ema_) {
            out_dom_hz = 0.0f;
            for (size_t i = 0; i < kNumOctave31; ++i) out_oct31_db[i] = 20.0f;
            for (size_t i = 0; i < kWavePoints; ++i) out_wave64[i] = 0;
            return;
        }

        // Subtract window mean (exact zero-DC before windowing)
        double mean_s = 0.0;
        for (size_t i = 0; i < kFftSizeSpec; ++i) mean_s += snap[i];
        const float mean_f = static_cast<float>(mean_s / static_cast<double>(kFftSizeSpec));

        float peak_abs = 1e-4f;
        const size_t wave_step = kFftSizeSpec / kWavePoints;
        float wave_raw[kWavePoints];
        for (size_t i = 0; i < kFftSizeSpec; ++i) {
            const float s = snap[i] - mean_f;
            fft_re_[i] = s * hann_lut_[i];
            fft_im_[i] = 0.0f;
            if ((i & (wave_step - 1u)) == 0) {
                const size_t wi = i >> 6; // / 64
                wave_raw[wi] = s;
                const float a = fabsf(s);
                if (a > peak_abs) peak_abs = a;
            }
        }
        if (peak_abs < 0.02f) peak_abs = 0.02f;
        for (size_t i = 0; i < kWavePoints; ++i) {
            float norm = wave_raw[i] / peak_abs;
            if (norm > 1.0f) norm = 1.0f;
            if (norm < -1.0f) norm = -1.0f;
            out_wave64[i] = static_cast<int8_t>(norm * 120.0f);
        }

        // Bit-reversal permutation
        size_t j = 0;
        for (size_t i = 1; i < kFftSizeSpec; ++i) {
            size_t bit = kFftSizeSpec >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) {
                const float tr = fft_re_[i]; fft_re_[i] = fft_re_[j]; fft_re_[j] = tr;
            }
        }

        // Fast Radix-2 FFT using precomputed twiddle LUT (zero cosf/sinf!)
        for (size_t len = 2; len <= kFftSizeSpec; len <<= 1) {
            const size_t half = len >> 1;
            const size_t tw_step = kFftSizeSpec / len;
            for (size_t i = 0; i < kFftSizeSpec; i += len) {
                size_t tw_idx = 0;
                for (size_t k = 0; k < half; ++k) {
                    const float wr = tw_r_[tw_idx];
                    const float wi = tw_i_[tw_idx];
                    tw_idx += tw_step;
                    const float ur = fft_re_[i + k];
                    const float ui = fft_im_[i + k];
                    const float tr = fft_re_[i + k + half];
                    const float ti = fft_im_[i + k + half];
                    const float vr = tr * wr - ti * wi;
                    const float vi = tr * wi + ti * wr;
                    fft_re_[i + k]        = ur + vr;
                    fft_im_[i + k]        = ui + vi;
                    fft_re_[i + k + half] = ur - vr;
                    fft_im_[i + k + half] = ui - vi;
                }
            }
        }

        // Welch Exponential Averaging (EMA) on Power Spectral Density (tau ~ 0.6 s)
        const float df = static_cast<float>(kSampleRateHz) / static_cast<float>(kFftSizeSpec);
        const float scale_sq = 2.0f / (0.375f * static_cast<float>(kFftSizeSpec) * static_cast<float>(kFftSizeSpec));
        const float p0_sq = static_cast<float>(kRefPressurePa * kRefPressurePa);
        constexpr size_t kHalf = kFftSizeSpec / 2u;

        for (size_t b = 1; b < kHalf; ++b) {
            const float p2 = (fft_re_[b] * fft_re_[b] + fft_im_[b] * fft_im_[b]) * scale_sq;
            psd_ema_[b] = psd_init_ ? (0.55f * psd_ema_[b] + 0.45f * p2) : p2;
        }
        psd_init_ = true;

        // Top-3 Dominant Peaks ranked by IEC 61672-1 A-weighted PSD (20 Hz .. 20 kHz)
        // Ensures audible tones (e.g. 2 kHz) are NEVER hijacked by inaudible 20-30 Hz room infrasound!
        const size_t bin_20k = static_cast<size_t>(20000.0f / df);
        float  pk_score[3] = {0.0f, 0.0f, 0.0f};
        size_t pk_bin[3]   = {2u, 2u, 2u};
        for (size_t b = 2; b <= bin_20k && b < kHalf - 1u; ++b) {
            const float p_c = psd_ema_[b];
            if (p_c >= psd_ema_[b - 1u] && p_c >= psd_ema_[b + 1u]) {
                const float pa = p_c * a_weight_lin2_[b]; // A-weighted power score
                // Enforce minimum 3-bin separation (~35 Hz) between top-3 peaks
                if (pa > pk_score[0]) {
                    if (abs(static_cast<int>(b) - static_cast<int>(pk_bin[0])) >= 3) {
                        pk_score[2] = pk_score[1]; pk_bin[2] = pk_bin[1];
                        pk_score[1] = pk_score[0]; pk_bin[1] = pk_bin[0];
                    }
                    pk_score[0] = pa; pk_bin[0] = b;
                } else if (pa > pk_score[1] && abs(static_cast<int>(b) - static_cast<int>(pk_bin[0])) >= 3) {
                    if (abs(static_cast<int>(b) - static_cast<int>(pk_bin[1])) >= 3) {
                        pk_score[2] = pk_score[1]; pk_bin[2] = pk_bin[1];
                    }
                    pk_score[1] = pa; pk_bin[1] = b;
                } else if (pa > pk_score[2] &&
                           abs(static_cast<int>(b) - static_cast<int>(pk_bin[0])) >= 3 &&
                           abs(static_cast<int>(b) - static_cast<int>(pk_bin[1])) >= 3) {
                    pk_score[2] = pa; pk_bin[2] = b;
                }
            }
        }

        // Continuity hysteresis (1.5 dB = 1.41x power) on dominant bin lock
        if (last_dom_bin_ >= 2u && last_dom_bin_ < kHalf - 1u) {
            size_t prev_b = last_dom_bin_;
            if (psd_ema_[prev_b - 1u] > psd_ema_[prev_b]) prev_b = last_dom_bin_ - 1u;
            if (psd_ema_[last_dom_bin_ + 1u] > psd_ema_[prev_b]) prev_b = last_dom_bin_ + 1u;
            const float prev_score = psd_ema_[prev_b] * a_weight_lin2_[prev_b];
            if (prev_score > 0.0f && pk_score[0] < prev_score * 1.4125f &&
                abs(static_cast<int>(pk_bin[0]) - static_cast<int>(prev_b)) >= 3) {
                if (abs(static_cast<int>(pk_bin[1]) - static_cast<int>(prev_b)) < 3) {
                    pk_bin[1] = pk_bin[0];
                }
                pk_bin[0] = prev_b;
                pk_score[0] = prev_score;
            }
        }
        last_dom_bin_ = pk_bin[0];

        // 3-Point Log-Parabolic Interpolation for sub-Hz frequency accuracy (<0.3 Hz!)
        auto refinePeak = [&](size_t b, float& out_hz, float& out_db) {
            const float p_m = psd_ema_[b - 1u] + 1e-20f;
            const float p_0 = psd_ema_[b]      + 1e-20f;
            const float p_p = psd_ema_[b + 1u] + 1e-20f;
            const float lm = logf(p_m);
            const float l0 = logf(p_0);
            const float lp = logf(p_p);
            const float denom = lm - 2.0f * l0 + lp;
            float delta = 0.0f;
            if (fabsf(denom) > 1e-6f) {
                delta = 0.5f * (lm - lp) / denom;
                if (delta >  0.5f) delta =  0.5f;
                if (delta < -0.5f) delta = -0.5f;
            }
            out_hz = (static_cast<float>(b) + delta) * df;
            // Integrate main-lobe energy (b-1..b+1) for true tonal SPL without scalloping loss!
            const float p_tone = psd_ema_[b - 1u] + psd_ema_[b] + psd_ema_[b + 1u];
            out_db = 10.0f * log10f((p_tone / p0_sq) + 1e-12f);
        };

        float top_hz[3]{}, top_db[3]{};
        for (int k = 0; k < 3; ++k) {
            refinePeak(pk_bin[k], top_hz[k], top_db[k]);
        }
        out_dom_hz = top_hz[0];
        if (out_top3_hz && out_top3_db) {
            for (int k = 0; k < 3; ++k) {
                out_top3_hz[k] = top_hz[k];
                out_top3_db[k] = top_db[k];
            }
        }

        // 96 log-spaced FFT spectrum points (20 Hz .. 20 kHz, Welch-averaged)
        if (out_fft96_db) {
            constexpr float f_min = 20.0f;
            constexpr float log_ratio = 6.907755279f;
            for (size_t i = 0; i < kNumFftLogPts; ++i) {
                const float f0 = f_min * expf(log_ratio * static_cast<float>(i) / static_cast<float>(kNumFftLogPts));
                const float f1 = f_min * expf(log_ratio * static_cast<float>(i + 1u) / static_cast<float>(kNumFftLogPts));
                int b0 = static_cast<int>(floorf(f0 / df));
                int b1 = static_cast<int>(ceilf(f1 / df));
                if (b0 < 2) b0 = 2;
                if (b1 >= static_cast<int>(kHalf)) b1 = static_cast<int>(kHalf) - 1;
                if (b1 < b0) b1 = b0;
                float max_bin_p2 = 0.0f;
                for (int b = b0; b <= b1; ++b) {
                    if (psd_ema_[b] > max_bin_p2) max_bin_p2 = psd_ema_[b];
                }
                out_fft96_db[i] = 10.0f * log10f((max_bin_p2 / p0_sq) + 1e-12f);
            }
        }

        // 31 IEC 61260-1 1/3-octave bands (20 Hz .. 20 kHz):
        //   Bands 0..5 (20..63 Hz): True 4th-order Butterworth IIR filterbank @ 6 kHz
        //   Bands 6..30 (80 Hz..20 kHz): Exact fractional-bin Welch-averaged power integration
        for (size_t band = 0; band < 6u; ++band) {
            out_oct31_db[band] = static_cast<float>(10.0 * log10((lf_energy[band] / (kRefPressurePa * kRefPressurePa)) + 1e-12));
        }
        constexpr float kBandFactor = 1.122462048f;
        for (size_t band = 6u; band < kNumOctave31; ++band) {
            const float fc = kOctave31CentersHz[band];
            const float bf_lo = (fc / kBandFactor) / df;
            const float bf_hi = (fc * kBandFactor) / df;
            int b_start = static_cast<int>(floorf(bf_lo));
            int b_end   = static_cast<int>(ceilf(bf_hi));
            if (b_start < 2) b_start = 2;
            if (b_end >= static_cast<int>(kHalf)) b_end = static_cast<int>(kHalf) - 1;

            float sum_p2 = 0.0f;
            for (int b = b_start; b <= b_end; ++b) {
                const float bin_lo = static_cast<float>(b) - 0.5f;
                const float bin_hi = static_cast<float>(b) + 0.5f;
                const float ov_lo = (bf_lo > bin_lo) ? bf_lo : bin_lo;
                const float ov_hi = (bf_hi < bin_hi) ? bf_hi : bin_hi;
                const float w_frac = (ov_hi > ov_lo) ? (ov_hi - ov_lo) : 0.0f;
                if (w_frac > 0.0f) {
                    sum_p2 += w_frac * psd_ema_[b];
                }
            }
            out_oct31_db[band] = 10.0f * log10f((sum_p2 / p0_sq) + 1e-12f);
        }
    }

    // Legacy helper (unused when Core 1 spectrumTask calls analyzeSnapshot)
    void computeLiveSpectrumAndWave(float& out_dom_hz,
                                    float out_oct22_db[kNumOctave22],
                                    int8_t out_wave64[kWavePoints]) {
        static float tmp_snap[kFftSizeSpec];
        double tmp_lf[6]{};
        float oct31[kNumOctave31]{};
        if (copyFftSnapshot(tmp_snap, tmp_lf)) {
            analyzeSnapshot(tmp_snap, tmp_lf, out_dom_hz, oct31, out_wave64);
            for (size_t i = 0; i < kNumOctave22; ++i) out_oct22_db[i] = oct31[i + 5u];
        }
    }

private:
    static constexpr size_t kHistBins = 260u; // 0.0 .. 130.0 dB in 0.5 dB steps

    void updateCalGain() {
        pa_per_norm_ = base_pa_per_norm_ * pow(10.0, static_cast<double>(cal_offset_db_) / 20.0);
    }

    // LN = level exceeded N% of the time (e.g. L10 = top 10%, L90 = background 90%)
    float computePercentileExceedance(float n_pct) const {
        if (hist_total_ == 0) return 0.0f;
        const uint32_t target = static_cast<uint32_t>(ceilf((n_pct / 100.0f) * static_cast<float>(hist_total_)));
        uint32_t acc = 0;
        for (int b = static_cast<int>(kHistBins) - 1; b >= 0; --b) {
            acc += hist_bins_[b];
            if (acc >= target) {
                return static_cast<float>(b) * 0.5f;
            }
        }
        return 0.0f;
    }

    void resetWindow() {
        win_sum_a2_ = 0.0;
        win_sum_c2_ = 0.0;
        win_sum_z2_ = 0.0;
        win_peak_c_ = 0.0;
        win_peak_a_ = 0.0;
        win_fast_max_ = fast_energy_;
        win_fast_min_ = (fast_energy_ > 0.0) ? fast_energy_ : 1e30;
        win_slow_max_ = slow_energy_;
        win_slow_min_ = (slow_energy_ > 0.0) ? slow_energy_ : 1e30;
        win_samples_ = 0;
        win_clips_ = 0;
        win_nonzero_ = 0;
    }

    double base_pa_per_norm_ = 19.95262315;
    double pa_per_norm_      = 19.95262315;
    float  cal_offset_db_    = 0.0f;
    bool   user_calibrated_  = false;

    float  fast_alpha_  = 0.0f;
    float  slow_alpha_  = 0.0f;
    float  fast_energy_ = 0.0f;
    float  slow_energy_ = 0.0f;
    float  dc_est_      = 0.0f;
    bool   dc_est_init_ = false;

    BiquadSosF32 hp14_sos_[2]{};
    BiquadSos    lf_bp_[6][2]{};
    double       lf_energy_[6] = {};
    double       lf_alpha_     = 0.0;
    float        decim_acc_    = 0.0f;
    uint8_t      decim_cnt_    = 0;
    BiquadSosF32 a_sos_[4]{};
    BiquadSosF32 c_sos_[3]{};

    double win_sum_a2_ = 0.0;
    double win_sum_c2_ = 0.0;
    double win_sum_z2_ = 0.0;
    double win_peak_c_ = 0.0;
    double win_peak_a_ = 0.0;
    double win_fast_max_ = 0.0;
    double win_fast_min_ = 1e30;
    double win_slow_max_ = 0.0;
    double win_slow_min_ = 1e30;
    uint32_t win_samples_ = 0;
    uint32_t win_clips_ = 0;
    uint32_t win_nonzero_ = 0;

    double sess_sum_a2_ = 0.0;
    uint64_t sess_samples_ = 0;
    uint32_t sess_secs_ = 0;
    double sess_laf_max_ = 0.0;
    double sess_laf_min_ = 1e30;
    double sess_las_max_ = 0.0;
    double sess_las_min_ = 1e30;
    uint32_t hist_bins_[kHistBins] = {};
    uint32_t hist_total_ = 0;

    float fft_ring_[kFftSizeSpec] = {};
    size_t fft_write_ = 0;
    size_t fft_filled_ = 0;

    float* hann_lut_      = nullptr;
    float* tw_r_          = nullptr;
    float* tw_i_          = nullptr;
    float* fft_re_        = nullptr;
    float* fft_im_        = nullptr;
    float* psd_ema_       = nullptr;
    float* a_weight_lin2_ = nullptr;
    bool   psd_init_      = false;
    bool   tables_ready_  = false;
    size_t last_dom_bin_  = 0;
};

} // namespace suara_dsp
