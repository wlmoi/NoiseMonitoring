#pragma once

#include "calibration_layers.h"
#include "oct31_filterbank.h"

#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

// SUARA V7 Acoustic DSP Engine (48 kHz)
// Alur 1 jalur:
//   Step 1: dspStep1_ScaleToPascal
//   Step 2: dspStep2_FilterHpfOrder5 (toggle true/false)
//   Step 3: dspStep3_FilterBankOct31 (31 pita 1/3 oktaf, 20 Hz .. 20 kHz)
//   Step 4: dspStep4_ApplyCalibrationLayers (Layer1po + Layer2_20Hz..20000Hz)
//   Step 5: dspStep5_ComputeLeqFromBands (LAeq dan LZeq mengikuti SLM)

namespace suara_dsp {

static constexpr uint32_t kSampleRateHz      = 48000u;
static constexpr double   kRefPressurePa     = 20.0e-6;
static constexpr double   kInmp441SensDbfs94 = -26.0;
static constexpr double   kNorm24Scale       = 1.0 / 8388608.0;
static constexpr size_t   kFftSizeSpec       = 4096u;
static constexpr size_t   kFftSizeOled       = kFftSizeSpec;
static constexpr size_t   kNumOctave31       = 31u;
static constexpr size_t   kNumOctave22       = 22u;
static constexpr size_t   kNumFftLogPts      = 96u;
static constexpr size_t   kWavePoints        = 64u;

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

struct AcousticCharProfile {
    char  freq_label[22]       = "BROADBAND";
    char  time_label[22]       = "STEADY";
    char  freq_type[16]        = "BROADBAND";       // Clean CSV enum: TONAL | LOW_FREQ_NOISE | BROADBAND
    char  time_type[16]        = "STEADY";          // Clean CSV enum: IMPULSIVE | FLUCTUATING | STEADY
    bool  tonal_detected       = false;
    float tonal_hz             = 0.0f;
    float tone_prom_db         = 0.0f;
    float lz_minus_la_db       = 0.0f;
    float lafmax_minus_laeq_db = 0.0f;
    float l10_minus_l90_db     = 0.0f;
    bool  valid                = false;
};

// Zero-heat acoustic physics profiler (Murphy & King 2022 Ch. 2 & 8.5.2; ISO 1996-2)
inline void computeAcousticCharProfile(const float oct31_db[kNumOctave31],
                                       float laeq_db,
                                       float lzeq_db,
                                       float lafmax_minus_laeq_db,
                                       float l10_minus_l90_db,
                                       AcousticCharProfile& out) {
    out = AcousticCharProfile{};
    out.valid = true;
    const float lz_la = lzeq_db - laeq_db;
    out.lz_minus_la_db = lz_la;
    out.lafmax_minus_laeq_db = (lafmax_minus_laeq_db > 0.0f) ? lafmax_minus_laeq_db : 0.0f;
    out.l10_minus_l90_db     = (l10_minus_l90_db > 0.0f) ? l10_minus_l90_db : 0.0f;

    // 1. Frequency Char: ISO 1996-2 / Murphy & King Sec. 2.1.3 prominent discrete tone check (63 Hz .. 6.3 kHz)
    float best_excess = -1.0f;
    float best_prom   = 0.0f;
    size_t best_idx   = 17u;
    for (size_t i = 5u; i <= 25u; ++i) {
        const float nbr = (oct31_db[i - 1u] > oct31_db[i + 1u]) ? oct31_db[i - 1u] : oct31_db[i + 1u];
        const float prom = oct31_db[i] - nbr;
        const float hz = kOctave31CentersHz[i];
        const float thresh = (hz <= 125.0f) ? 15.0f : ((hz <= 400.0f) ? 8.0f : 5.0f);
        const float excess = prom - thresh;
        if (excess >= 0.0f && excess > best_excess) {
            best_excess = excess;
            best_prom   = prom;
            best_idx    = i;
        }
    }

    if (best_excess >= 0.0f) {
        out.tonal_detected = true;
        out.tonal_hz       = kOctave31CentersHz[best_idx];
        out.tone_prom_db   = best_prom;
        snprintf(out.freq_type, sizeof(out.freq_type), "TONAL");
        if (out.tonal_hz >= 1000.0f) {
            const float khz = out.tonal_hz / 1000.0f;
            if (fabsf(khz - roundf(khz)) < 0.05f) {
                snprintf(out.freq_label, sizeof(out.freq_label), "TONAL %.0f KHZ", khz);
            } else {
                snprintf(out.freq_label, sizeof(out.freq_label), "TONAL %.1f KHZ", khz);
            }
        } else {
            snprintf(out.freq_label, sizeof(out.freq_label), "TONAL %.0f HZ", out.tonal_hz);
        }
    } else if (lz_la >= 10.0f) {
        snprintf(out.freq_type, sizeof(out.freq_type), "LOW_FREQ_NOISE");
        snprintf(out.freq_label, sizeof(out.freq_label), "LOW FREQ NOISE");
    } else {
        snprintf(out.freq_type, sizeof(out.freq_type), "BROADBAND");
        snprintf(out.freq_label, sizeof(out.freq_label), "BROADBAND");
    }

    // 2. Time Char: Murphy & King Sec. 2.4 & 7.4.5 (Impulsive vs Fluctuating vs Steady)
    if (out.lafmax_minus_laeq_db >= 10.0f) {
        snprintf(out.time_type, sizeof(out.time_type), "IMPULSIVE");
        snprintf(out.time_label, sizeof(out.time_label), "IMPULSIVE");
    } else if (out.l10_minus_l90_db >= 6.0f) {
        snprintf(out.time_type, sizeof(out.time_type), "FLUCTUATING");
        snprintf(out.time_label, sizeof(out.time_label), "FLUCTUATING");
    } else {
        snprintf(out.time_type, sizeof(out.time_type), "STEADY");
        snprintf(out.time_label, sizeof(out.time_label), "STEADY");
    }
}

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
    float lae_sel_db      = 0.0f;
    float l10_db          = 0.0f;
    float l50_db          = 0.0f;
    float l90_db          = 0.0f;
    float l95_db          = 0.0f;
    float lf_ratio_db     = 0.0f;
    float crest_db        = 0.0f;
    float dominant_hz     = 0.0f;
    float cal_offset_db   = 0.0f;
    uint32_t session_secs = 0;
    uint32_t clip_count   = 0;
    double raw_sum_norm2  = 0.0;
    uint32_t sample_count = 0;
    bool overload         = false;
    bool underrange       = false;
    bool user_calibrated  = false;
    bool hpf_order5_on    = true;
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
    float totalLayer1OffsetDb() const { return suara_cal::Layer1po + cal_offset_db_; }
    bool isUserCalibrated() const { return user_calibrated_; }

    // Toggle Filter HPF Orde-5: true = aktif, false = nonaktif (bypass)
    void setHpfOrder5Enabled(bool enabled) {
        if (enable_hpf_order5_ != enabled) {
            enable_hpf_order5_ = enabled;
            resetHpfOrder5State();
        }
    }

    bool isHpfOrder5Enabled() const { return enable_hpf_order5_; }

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
        laf10s_write_ = 0;
        laf10s_count_ = 0;
        laf10s_sample_acc_ = 0;
        resetMinuteTimeStats();
    }

    void resetMinuteTimeStats() {
        for (size_t i = 0; i < kHistBins; ++i) min_hist_bins_[i] = 0;
        min_laf_count_   = 0;
        min_laf_max_db_  = -120.0f;
        min_laf_sum_lin_ = 0.0;
    }

    // Finalize exact 60-second L10, L90, and LAFmax - LAeq from 125 ms IEC Fast samples, then reset for next minute
    void finishMinuteTimeStats(float& out_l10_db,
                               float& out_l90_db,
                               float& out_lafmax_minus_laeq_db) {
        if (min_laf_count_ == 0u) {
            computeRecent10sTimeStats(out_l10_db, out_l90_db, out_lafmax_minus_laeq_db);
            return;
        }
        auto pctFromMinHist = [&](float exceed_pct) -> float {
            const uint32_t target = static_cast<uint32_t>(ceilf((exceed_pct / 100.0f) * static_cast<float>(min_laf_count_)));
            uint32_t acc = 0;
            for (int b = static_cast<int>(kHistBins) - 1; b >= 0; --b) {
                acc += min_hist_bins_[b];
                if (acc >= target) return static_cast<float>(b) * 0.5f;
            }
            return 0.0f;
        };
        out_l10_db = pctFromMinHist(10.0f);
        out_l90_db = pctFromMinHist(90.0f);
        const float laeq_min = static_cast<float>(10.0 * log10((min_laf_sum_lin_ / static_cast<double>(min_laf_count_)) + 1e-12));
        const float diff = min_laf_max_db_ - laeq_min;
        out_lafmax_minus_laeq_db = (diff > 0.0f) ? diff : 0.0f;
        resetMinuteTimeStats();
    }

    // Compute exact 10-second rolling LAFmax - LAeq and L10 - L90 from 125 ms IEC Fast samples (<0.01 ms CPU)
    void computeRecent10sTimeStats(float& out_l10_db,
                                   float& out_l90_db,
                                   float& out_lafmax_minus_laeq_db) const {
        if (laf10s_count_ == 0u) {
            out_l10_db = 0.0f;
            out_l90_db = 0.0f;
            out_lafmax_minus_laeq_db = 0.0f;
            return;
        }
        float tmp[kLaf10sRingSize];
        const size_t n = laf10s_count_;
        double sum_lin = 0.0;
        float max_db = -120.0f;
        for (size_t i = 0; i < n; ++i) {
            const float v = laf10s_ring_[i];
            tmp[i] = v;
            if (v > max_db) max_db = v;
            sum_lin += pow(10.0, static_cast<double>(v) / 10.0);
        }
        // Simple insertion sort (n <= 80 -> <10 microseconds on ESP32-S3)
        for (size_t i = 1; i < n; ++i) {
            const float key = tmp[i];
            size_t j = i;
            while (j > 0 && tmp[j - 1] > key) {
                tmp[j] = tmp[j - 1];
                --j;
            }
            tmp[j] = key;
        }
        const size_t idx_l90 = (n > 1u) ? ((n - 1u) * 10u) / 100u : 0u; // 90% exceedance = 10th percentile
        const size_t idx_l10 = (n > 1u) ? ((n - 1u) * 90u) / 100u : 0u; // 10% exceedance = 90th percentile
        out_l90_db = tmp[idx_l90];
        out_l10_db = tmp[idx_l10];
        const float laeq_10s = static_cast<float>(10.0 * log10((sum_lin / static_cast<double>(n)) + 1e-12));
        const float diff = max_db - laeq_10s;
        out_lafmax_minus_laeq_db = (diff > 0.0f) ? diff : 0.0f;
    }

    void reset() {
        setSensitivityDbfsAt94dB(kInmp441SensDbfs94);
        enable_hpf_order5_ = suara_cal::kEnableHpfOrder5;
        resetHpfOrder5State();

        // Filter bank menerima sinyal yang sudah melewati Step 2 (HPF Orde-5 tunggal)
        octave_bank_.init(1.0f, false);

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
        resetSession();
        resetWindow();
    }

    // Step 1: Konversi sampel I2S 24-bit ke tekanan akustik nominal (Pa)
    inline float dspStep1_ScaleToPascal(int32_t raw_i2s_word, float& out_x_norm) {
        const int32_t s24 = raw_i2s_word >> 8;
        if (s24 >= 8388000 || s24 <= -8388000) {
            ++win_clips_;
        }
        if (s24 != 0 && s24 != -1) {
            ++win_nonzero_;
        }
        out_x_norm = static_cast<float>(s24) * static_cast<float>(kNorm24Scale);
        return out_x_norm * static_cast<float>(base_pa_per_norm_);
    }

    // Step 2: Pra-pengkondisian HPF Orde-5 Butterworth (fc = 14 Hz, hardware float32 FPU, toggle true/false)
    inline float dspStep2_FilterHpfOrder5(float x_pa) {
        if (!enable_hpf_order5_) {
            return x_pa;
        }
        float y = oct31::processBiquadDf2t(x_pa, oct31::kHpfOrder5Sos[0], hpf5_st_[0]);
        y       = oct31::processBiquadDf2t(y,    oct31::kHpfOrder5Sos[1], hpf5_st_[1]);
        y       = oct31::processBiquadDf2t(y,    oct31::kHpfOrder5Sos[2], hpf5_st_[2]);
        return y;
    }

    // Step 3: Filter Bank 1/3 Oktaf domain waktu (31 pita, 20 Hz .. 20 kHz)
    inline void dspStep3_FilterBankOct31(const float* pz_raw_block, size_t count) {
        octave_bank_.processChunk(pz_raw_block, count);
    }

    // Step 4: Terapkan Kalibrasi Layer 1 (Layer1po) dan Layer 2 (Layer2_20Hz .. Layer2_20000Hz)
    inline void dspStep4_ApplyCalibrationLayers(float band_db[oct31::kNumBands]) const {
        suara_cal::calApplyAllBands(band_db, cal_offset_db_);
    }

    // Step 5: Hitung LAeq dan LZeq dari 31 pita terkalibrasi (standar SLM IEC 61672-1)
    inline void dspStep5_ComputeLeqFromBands(const float cal_band_db[oct31::kNumBands],
                                             float& out_laeq_db,
                                             float& out_lzeq_db) const {
        suara_cal::calSynthesizeLeqAAndZ(cal_band_db, out_laeq_db, out_lzeq_db);
    }

    // Jalankan Step 1 -> Step 2 -> Step 3 pada satu blok I2S 48 kHz
    void processI2sBlock(const int32_t* samples, size_t count) {
        if (!samples || count == 0) return;

        constexpr size_t kChunkMax = 128u;
        float pz_raw_chunk[kChunkMax];
        const float layer1_gain = static_cast<float>(layer1_linear_gain_);

        float blk_sum_a2   = 0.0f;
        float blk_sum_c2   = 0.0f;
        float blk_sum_z2   = 0.0f;
        float blk_sum_raw2 = 0.0f;

        size_t pos = 0u;
        while (pos < count) {
            const size_t n = (count - pos > kChunkMax) ? kChunkMax : (count - pos);
            for (size_t i = 0u; i < n; ++i) {
                float x_norm = 0.0f;
                const float x_pa   = dspStep1_ScaleToPascal(samples[pos + i], x_norm);
                const float pz_raw = dspStep2_FilterHpfOrder5(x_pa);
                pz_raw_chunk[i]    = pz_raw;
                blk_sum_raw2      += x_norm * x_norm;

                // Apply Layer1po + user offset for IEC 125 ms Fast/Slow A-weighted time-character detector
                // Thermal/CPU optimization: skip unused C-weighting (3 biquads) and unused 48 kHz FFT ring copy
                const float pz_cal = pz_raw * layer1_gain;

                float pa = a_sos_[0].process(pz_cal);
                pa = a_sos_[1].process(pa);
                pa = a_sos_[2].process(pa);
                pa = a_sos_[3].process(pa);

                const float pa2 = pa * pa;
                const float pz2 = pz_cal * pz_cal;

                blk_sum_a2 += pa2;
                blk_sum_c2 += pz2;
                blk_sum_z2 += pz2;

                const float abs_pa = fabsf(pa);
                if (abs_pa > win_peak_a_) win_peak_a_ = abs_pa;
                if (abs_pa > win_peak_c_) win_peak_c_ = abs_pa;

                fast_energy_ += fast_alpha_ * (pa2 - fast_energy_);
                slow_energy_ += slow_alpha_ * (pa2 - slow_energy_);
                if (fast_energy_ > win_fast_max_) win_fast_max_ = fast_energy_;
                if (fast_energy_ < win_fast_min_) win_fast_min_ = fast_energy_;
                if (slow_energy_ > win_slow_max_) win_slow_max_ = slow_energy_;
                if (slow_energy_ < win_slow_min_) win_slow_min_ = slow_energy_;

                // Record one 125 ms IEC Fast LAF sample every 6,000 samples (8 Hz -> 10s ring + 60s minute histogram)
                if (++laf10s_sample_acc_ >= 6000u) {
                    laf10s_sample_acc_ = 0u;
                    const double p0_sq = kRefPressurePa * kRefPressurePa;
                    const float laf_db = static_cast<float>(10.0 * log10((static_cast<double>(fast_energy_) / p0_sq) + 1e-12));
                    if (isfinite(laf_db) && laf_db > -60.0f) {
                        laf10s_ring_[laf10s_write_] = laf_db;
                        laf10s_write_ = (laf10s_write_ + 1u) % kLaf10sRingSize;
                        if (laf10s_count_ < kLaf10sRingSize) ++laf10s_count_;

                        int mbin = static_cast<int>(floorf(laf_db * 2.0f));
                        if (mbin < 0) mbin = 0;
                        if (mbin >= static_cast<int>(kHistBins)) mbin = static_cast<int>(kHistBins) - 1;
                        min_hist_bins_[mbin]++;
                        min_laf_count_++;
                        if (laf_db > min_laf_max_db_) min_laf_max_db_ = laf_db;
                        min_laf_sum_lin_ += pow(10.0, static_cast<double>(laf_db) / 10.0);
                    }
                }
            }

            dspStep3_FilterBankOct31(pz_raw_chunk, n);
            pos += n;
        }

        win_sum_a2_   += static_cast<double>(blk_sum_a2);
        win_sum_c2_   += static_cast<double>(blk_sum_c2);
        win_sum_z2_   += static_cast<double>(blk_sum_z2);
        win_sum_raw2_ += static_cast<double>(blk_sum_raw2);
        sess_sum_a2_  += static_cast<double>(blk_sum_a2);
        sess_samples_ += count;
        win_samples_  += static_cast<uint32_t>(count);
    }

    // Tutup jendela filter bank (60 detik) lalu terapkan Step 4 (Layer 1 + Layer 2)
    void finishOctaveWindow(float out_db[oct31::kNumBands]) {
        octave_bank_.getBandsDb(out_db, oct31::ReadMode::LEQ_WINDOW);
        octave_bank_.resetAccumulators();
        dspStep4_ApplyCalibrationLayers(out_db);
    }

    // Baca level Slow 1 detik per pita lalu terapkan Step 4 (Layer 1 + Layer 2)
    void readSlowOctaveBands(float out_db[oct31::kNumBands]) {
        octave_bank_.getBandsDb(out_db, oct31::ReadMode::SLOW_1S);
        dspStep4_ApplyCalibrationLayers(out_db);
    }

    // Tutup jendela 1 detik untuk ringkasan metrik live
    AcousticSnapshot finalizeWindow() {
        AcousticSnapshot out{};
        out.sample_count    = win_samples_;
        out.clip_count      = win_clips_;
        out.raw_sum_norm2   = win_sum_raw2_;
        out.cal_offset_db   = totalLayer1OffsetDb();
        out.user_calibrated = user_calibrated_;
        out.hpf_order5_on   = enable_hpf_order5_;
        out.signal_ok       = (win_samples_ > 0 && win_nonzero_ > (win_samples_ / 20u));

        if (win_samples_ > 0) {
            const double inv_n   = 1.0 / static_cast<double>(win_samples_);
            const double p0_sq   = kRefPressurePa * kRefPressurePa;
            const double mean_a2 = win_sum_a2_ * inv_n;
            const double mean_c2 = win_sum_c2_ * inv_n;
            const double mean_z2 = win_sum_z2_ * inv_n;

            out.laeq_1s_db  = static_cast<float>(10.0 * log10((mean_a2 / p0_sq) + 1e-12));
            out.lceq_1s_db  = static_cast<float>(10.0 * log10((mean_c2 / p0_sq) + 1e-12));
            out.lzeq_1s_db  = static_cast<float>(10.0 * log10((mean_z2 / p0_sq) + 1e-12));
            out.laf_db      = static_cast<float>(10.0 * log10((fast_energy_ / p0_sq) + 1e-12));
            out.las_db      = static_cast<float>(10.0 * log10((slow_energy_ / p0_sq) + 1e-12));
            out.laf_max_db  = static_cast<float>(10.0 * log10((win_fast_max_ / p0_sq) + 1e-12));
            out.laf_min_db  = static_cast<float>(10.0 * log10((win_fast_min_ / p0_sq) + 1e-12));
            out.las_max_db  = static_cast<float>(10.0 * log10((win_slow_max_ / p0_sq) + 1e-12));
            out.las_min_db  = static_cast<float>(10.0 * log10((win_slow_min_ / p0_sq) + 1e-12));
            out.lc_peak_db  = static_cast<float>(20.0 * log10((win_peak_c_ / kRefPressurePa) + 1e-12));
            out.la_peak_db  = static_cast<float>(20.0 * log10((win_peak_a_ / kRefPressurePa) + 1e-12));
            out.lf_ratio_db = out.lceq_1s_db - out.laeq_1s_db;
            out.crest_db    = out.lc_peak_db - out.lceq_1s_db;
            out.overload    = (win_clips_ > 0) || (out.lc_peak_db > 120.0f);
            out.underrange  = (out.laeq_1s_db < 28.0f);

            ++sess_secs_;
            if (win_fast_max_ > sess_laf_max_) sess_laf_max_ = win_fast_max_;
            if (win_fast_min_ < sess_laf_min_) sess_laf_min_ = win_fast_min_;
            if (win_slow_max_ > sess_las_max_) sess_las_max_ = win_slow_max_;
            if (win_slow_min_ < sess_las_min_) sess_las_min_ = win_slow_min_;

            const double sess_mean_a2 = (sess_samples_ > 0) ? (sess_sum_a2_ / static_cast<double>(sess_samples_)) : mean_a2;
            out.laeq_session_db = static_cast<float>(10.0 * log10((sess_mean_a2 / p0_sq) + 1e-12));
            out.lae_sel_db      = out.laeq_session_db + 10.0f * log10f(static_cast<float>(sess_secs_));
            out.session_secs    = sess_secs_;

            if (isfinite(out.laf_db) && out.laf_db > -60.0f) {
                int bin = static_cast<int>(floorf(out.laf_db * 2.0f));
                if (bin < 0) bin = 0;
                if (bin >= static_cast<int>(kHistBins)) bin = static_cast<int>(kHistBins) - 1;
                hist_bins_[bin]++;
                hist_total_++;
            }

            out.l10_db = computePercentileExceedance(10.0f);
            out.l50_db = computePercentileExceedance(50.0f);
            out.l90_db = computePercentileExceedance(90.0f);
            out.l95_db = computePercentileExceedance(95.0f);
            out.valid = true;
        }

        resetWindow();
        return out;
    }

    // Optional FFT helper tables (used only when FFT diagnostic mode is enabled)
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

    bool copyFftSnapshot(float out_buf[kFftSizeSpec]) {
        if (fft_filled_ < kFftSizeSpec) return false;
        const size_t w = fft_write_;
        const size_t tail = kFftSizeSpec - w;
        memcpy(out_buf, fft_ring_ + w, tail * sizeof(float));
        if (w > 0) {
            memcpy(out_buf + tail, fft_ring_, w * sizeof(float));
        }
        return true;
    }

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

    void analyzeSnapshot(const float snap[kFftSizeSpec],
                         const float octave_db[oct31::kNumBands],
                         float& out_dom_hz,
                         float out_oct31_db[kNumOctave31],
                         int8_t out_wave64[kWavePoints],
                         float* out_fft96_db = nullptr,
                         float* out_top3_hz = nullptr,
                         float* out_top3_db = nullptr,
                         float* out_raw_peak_hz = nullptr,
                         float* out_raw_peak_power = nullptr) {
        if (!snap || !hann_lut_ || !tw_r_ || !tw_i_ || !psd_ema_) {
            out_dom_hz = 0.0f;
            for (size_t i = 0; i < kNumOctave31; ++i) out_oct31_db[i] = 20.0f;
            for (size_t i = 0; i < kWavePoints; ++i) out_wave64[i] = 0;
            return;
        }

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
                const size_t wi = i >> 6;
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

        size_t j = 0;
        for (size_t i = 1; i < kFftSizeSpec; ++i) {
            size_t bit = kFftSizeSpec >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) {
                const float tr = fft_re_[i]; fft_re_[i] = fft_re_[j]; fft_re_[j] = tr;
            }
        }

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

        const float df = static_cast<float>(kSampleRateHz) / static_cast<float>(kFftSizeSpec);
        const float scale_sq = 2.0f / (0.375f * static_cast<float>(kFftSizeSpec) * static_cast<float>(kFftSizeSpec));
        const float p0_sq = static_cast<float>(kRefPressurePa * kRefPressurePa);
        constexpr size_t kHalf = kFftSizeSpec / 2u;

        float rawPeak = 0.0f;
        size_t rawBin = 0;
        for (size_t b = 1; b < kHalf; ++b) {
            const float p2 = (fft_re_[b] * fft_re_[b] + fft_im_[b] * fft_im_[b]) * scale_sq;
            if (b >= 2 && b * df <= 20000.0f && p2 > rawPeak) { rawPeak = p2; rawBin = b; }
            psd_ema_[b] = psd_init_ ? (0.55f * psd_ema_[b] + 0.45f * p2) : p2;
        }
        if (out_raw_peak_hz) *out_raw_peak_hz = rawBin * df;
        if (out_raw_peak_power) *out_raw_peak_power = rawPeak;
        psd_init_ = true;

        const size_t bin_20k = static_cast<size_t>(20000.0f / df);
        float  pk_score[3] = {0.0f, 0.0f, 0.0f};
        size_t pk_bin[3]   = {2u, 2u, 2u};
        for (size_t b = 2; b <= bin_20k && b < kHalf - 1u; ++b) {
            const float p_c = psd_ema_[b];
            if (p_c >= psd_ema_[b - 1u] && p_c >= psd_ema_[b + 1u]) {
                const float pa = p_c * a_weight_lin2_[b];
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

        static_assert(kNumOctave31 == oct31::kNumBands, "Octave payload size mismatch");
        memcpy(out_oct31_db, octave_db, oct31::kNumBands * sizeof(float));
    }

private:
    static constexpr size_t kHistBins = 260u;

    void resetHpfOrder5State() {
        for (uint8_t s = 0u; s < oct31::kHpfOrder5Sec; ++s) {
            hpf5_st_[s] = oct31::BiquadState{};
        }
    }

    void updateCalGain() {
        const double total_l1_db = static_cast<double>(suara_cal::Layer1po + cal_offset_db_);
        layer1_linear_gain_ = pow(10.0, total_l1_db / 20.0);
        pa_per_norm_ = base_pa_per_norm_ * layer1_linear_gain_;
    }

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
        win_sum_raw2_ = 0.0;
        win_nonzero_ = 0;
    }

    double base_pa_per_norm_   = 19.95262315;
    double layer1_linear_gain_ = 0.050118723;
    double pa_per_norm_        = 1.0;
    float  cal_offset_db_      = 0.0f;
    bool   user_calibrated_    = false;
    bool   enable_hpf_order5_  = suara_cal::kEnableHpfOrder5;

    float  fast_alpha_  = 0.0f;
    float  slow_alpha_  = 0.0f;
    float  fast_energy_ = 0.0f;
    float  slow_energy_ = 0.0f;

    oct31::BiquadState            hpf5_st_[oct31::kHpfOrder5Sec]{};
    oct31::Oct31FilterBank<false> octave_bank_{};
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
    double win_sum_raw2_ = 0.0;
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

    static constexpr size_t kLaf10sRingSize = 80u; // 80 x 125 ms = 10.0 s rolling window
    float    laf10s_ring_[kLaf10sRingSize] = {};
    size_t   laf10s_write_ = 0;
    size_t   laf10s_count_ = 0;
    uint32_t laf10s_sample_acc_ = 0;

    uint16_t min_hist_bins_[kHistBins] = {};
    uint32_t min_laf_count_   = 0;
    float    min_laf_max_db_  = -120.0f;
    double   min_laf_sum_lin_ = 0.0;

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
