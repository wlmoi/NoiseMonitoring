#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

#include "sonometri_types.h"
#include "sonometri_codec.h"

// ============================================================================
// SONOMETRI V1 — Traceable IEC 61672-1 Acoustic DSP (125 ms -> 10 s Engine)
// ============================================================================
// Preserves verified V7 I2S unpack, DC EMA, HPF14 2-SOS, K_cal, and A-weight
// 4-SOS biquads (max digital A-weight error 0.0064 dB @ 48 kHz).
// Implements:
//   - Sample-count-locked 125 ms blocks (6,000 samples @ 48 kHz)
//   - Energy-accumulated 10 s regular intervals (80 blocks = 480,000 samples)
//   - 4096-point Radix-2 FFT aggregated spectral energy over the 10 s window
//     with peak prominence quality check (returns UNKNOWN=0xFFFF on flat noise)
//   - Bounded RAM diagnostic trace ring (240 blocks = 30 s, NO octave logging)
//   - Zero dynamic allocation and zero I/O inside the audio hot path.
// ============================================================================

namespace sonometri_dsp {

static constexpr double kRefPressurePa      = 20.0e-6;         // p0 = 20 uPa
static constexpr double kRefPressureSqPa2   = kRefPressurePa * kRefPressurePa; // 4e-10 Pa^2
static constexpr double kInmp441SensDbfs94  = -26.0;           // Nominal -26 dBFS @ 94 dB SPL (1 Pa RMS)
static constexpr double kNorm24Scale        = 1.0 / 8388608.0; // 1 / 2^23
static constexpr int32_t kClipThreshold24   = 8388000;         // Signed 24-bit saturation guard

static constexpr size_t kFftSize            = 4096u;           // df = 48000 / 4096 = 11.71875 Hz/bin
static constexpr size_t kFftHalf            = kFftSize / 2u;   // 2048 positive bins
static constexpr size_t kTraceRingCapacity  = 240u;            // 240 * 125 ms = 30 s bounded RAM ring
static constexpr float  kDomProminenceMinDb = 6.0f;            // Minimum tonal prominence over spectral median
static constexpr float  kDomMinToneSplDb    = 25.0f;           // Reject silence/numerical floor peaks
static constexpr size_t kWavePoints         = 64u;             // Live oscilloscope only (never logged)
static constexpr size_t kNumOctave22        = 22u;             // Live 63 Hz..8 kHz 1/3-octave OLED display only (never logged)
static constexpr size_t kNumOctave31        = 31u;             // Live 20 Hz..20 kHz 1/3-octave Web display only (never logged)
static constexpr size_t kNumFftLogPts       = 96u;             // Live 96-pt log FFT Web display only (never logged)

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

struct LiveDisplaySnapshot {
    float    laeq_125ms_dba    = 0.0f;
    float    lzeq_125ms_dbz    = 0.0f;
    float    laf_dba           = 0.0f;
    float    last_laeq_10s_dba = 0.0f;
    float    last_lzeq_10s_dbz = 0.0f;
    uint16_t last_dom_hz_10s   = sonometri::kSentinelUnknownDomHz;
    uint16_t live_dom_hz       = sonometri::kSentinelUnknownDomHz;
    float    live_peak_hz      = 0.0f; // Always-responsive live A-weighted spectral peak for OLED/Web
    uint32_t blocks_in_window  = 0u;
    uint32_t samples_in_window = 0u;
    float    cal_offset_db     = 0.0f;
    bool     user_calibrated   = false;
    bool     clipping_now      = false;
    bool     signal_ok         = false;
    int8_t   wave64[kWavePoints]{};
    float    oct22_db[kNumOctave22]{};
    float    oct31_db[kNumOctave31]{};
    float    fft96_db[kNumFftLogPts]{};
};

class AcousticEngine10s {
public:
    AcousticEngine10s() { reset(1u); }

    ~AcousticEngine10s() {
        releaseBuffers();
    }

    // Must be called once during setup() (allocates static FFT LUTs & PSD accumulator outside audio loop)
    bool initBuffers() {
        if (buffers_ready_) return true;
        auto allocF = [](size_t n, bool fast_internal) -> float* {
#ifdef ESP_PLATFORM
            const uint32_t caps = fast_internal
                                      ? (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
                                      : (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            float* p = static_cast<float*>(heap_caps_calloc(n, sizeof(float), caps));
            if (p) return p;
#else
            (void)fast_internal;
#endif
            return new float[n]();
        };

        hann_lut_      = allocF(kFftSize, false);
        tw_r_          = allocF(kFftHalf, true);
        tw_i_          = allocF(kFftHalf, true);
        fft_re_        = allocF(kFftSize, true);
        fft_im_        = allocF(kFftSize, true);
        a_weight_lin2_ = allocF(kFftHalf, false);
        psd_10s_sum_   = allocF(kFftHalf, false);
        block_pz_ring_ = allocF(kFftSize, false);

        if (!hann_lut_ || !tw_r_ || !tw_i_ || !fft_re_ || !fft_im_ ||
            !a_weight_lin2_ || !psd_10s_sum_ || !block_pz_ring_) {
            releaseBuffers();
            return false;
        }

        const float df = static_cast<float>(sonometri::kSampleRateHz) / static_cast<float>(kFftSize);
        for (size_t i = 0; i < kFftSize; ++i) {
            hann_lut_[i] = 0.5f * (1.0f - cosf(6.28318530718f * static_cast<float>(i) /
                                               static_cast<float>(kFftSize - 1u)));
        }
        for (size_t k = 0; k < kFftHalf; ++k) {
            const float ang = -6.28318530718f * static_cast<float>(k) / static_cast<float>(kFftSize);
            tw_r_[k] = cosf(ang);
            tw_i_[k] = sinf(ang);
            const float f_hz = static_cast<float>(k) * df;
            a_weight_lin2_[k] = powf(10.0f, iecAWeightDb(f_hz) / 10.0f);
        }
        buffers_ready_ = true;
        return true;
    }

    void setNominalSensitivityDbfs(double sens_dbfs) {
        sens_dbfs_ = sens_dbfs;
        const double norm_rms_1pa = pow(10.0, sens_dbfs / 20.0);
        k_nom_pa_per_fs_ = (norm_rms_1pa > 1e-9) ? (1.0 / norm_rms_1pa) : 19.95262315;
        updateCalGain();
    }

    void setCalibrationOffsetDb(float offset_db, bool user_cal) {
        cal_offset_db_   = offset_db;
        user_calibrated_ = user_cal;
        updateCalGain();
    }

    float  calibrationOffsetDb() const { return cal_offset_db_; }
    double nominalSensitivityDbfs() const { return sens_dbfs_; }
    double effectiveKCalPaPerFs() const { return k_cal_pa_per_fs_; }
    bool   isUserCalibrated() const { return user_calibrated_; }

    void reset(uint32_t boot_session_id) {
        boot_session_id_ = boot_session_id;
        setNominalSensitivityDbfs(kInmp441SensDbfs94);

        // Verified V7 HPF14 4th-order Butterworth (2 SOS @ 48 kHz)
        hp14_sos_[0] = {9.983089268e-01f, -1.996617854e+00f, 9.983089268e-01f,
                        -1.996616177e+00f, 9.966195300e-01f, 0.0f, 0.0f};
        hp14_sos_[1] = {9.992983488e-01f, -1.998596698e+00f, 9.992983488e-01f,
                        -1.998595020e+00f, 9.985983757e-01f, 0.0f, 0.0f};

        // Verified V7 IEC 61672-1 A-weighting (4 SOS @ 48 kHz, max digital error 0.0064 dB)
        a_sos_[0] = {5.913312743e-01f, -1.182662549e+00f, 5.913312743e-01f,
                     -1.893870495e+00f, 8.951597691e-01f, 0.0f, 0.0f};
        a_sos_[1] = {1.000000000e+00f, -2.000000000e+00f, 1.000000000e+00f,
                     -1.994614456e+00f, 9.946217070e-01f, 0.0f, 0.0f};
        a_sos_[2] = {1.000000000e+00f,  6.520365440e-01f, 6.062256460e-02f,
                     -3.605833046e-01f, 2.728878163e-02f, 0.0f, 0.0f};
        a_sos_[3] = {1.000000000e+00f,  1.158018965e-01f, 0.000000000e+00f,
                      4.258808623e-01f, 0.000000000e+00f, 0.0f, 0.0f};

        fast_alpha_  = static_cast<float>(1.0 - exp(-1.0 / (0.125 * static_cast<double>(sonometri::kSampleRateHz))));
        fast_energy_ = 0.0f;
        dc_est_      = 0.0f;
        dc_est_init_ = false;

        total_blocks_since_boot_ = 0u;
        fft_ring_write_          = 0u;
        fft_ring_filled_         = 0u;
        trace_head_              = 0u;
        trace_count_             = 0u;
        resetBlock125ms();
        resetInterval10s();
    }

    static float iecAWeightDb(float f_hz) {
        if (f_hz < 5.0f) return -80.0f;
        const double f2 = static_cast<double>(f_hz) * static_cast<double>(f_hz);
        const double c1 = 20.598997 * 20.598997;
        const double c2 = 107.65265 * 107.65265;
        const double c3 = 737.86223 * 737.86223;
        const double c4 = 12194.217 * 12194.217;
        const double num = c4 * f2 * f2;
        const double den = (f2 + c1) * sqrt((f2 + c2) * (f2 + c3)) * (f2 + c4);
        const double ra = (den > 0.0) ? (num / den) : 1e-12;
        return static_cast<float>(20.0 * log10(ra + 1e-12) + 2.0);
    }

    // Report an external DMA/acquisition gap or overrun without fabricating samples
    void markGapOverrun() {
        blk_gap_ = true;
        int_gap_ = true;
    }

    // Feed raw 32-bit I2S words (mono-extracted active channel).
    // Sample-index locked: emits a finalized 125 ms block every 6,000 samples,
    // and emits a finalized 10 s RegularRecord10s every 80 blocks (480,000 samples).
    // Returns true if out_rec10s was emitted during this call.
    bool processSamples(const int32_t* raw_i2s,
                        size_t count,
                        uint32_t mono_now_ms,
                        uint32_t utc_now_s,
                        bool utc_valid,
                        sonometri::RegularRecord10s& out_rec10s) {
        if (!raw_i2s || count == 0u) return false;
        bool emitted_10s = false;

        const float pa_scale = static_cast<float>(k_cal_pa_per_fs_);
        const float norm24   = static_cast<float>(kNorm24Scale);

        for (size_t i = 0u; i < count; ++i) {
            if (int_samples_ == 0u && blk_samples_ == 0u) {
                int_start_mono_s_ = mono_now_ms / 1000u;
                int_start_utc_s_  = utc_valid ? utc_now_s : 0u;
                int_utc_valid_    = utc_valid;
            }
            if (blk_samples_ == 0u) {
                blk_start_mono_ms_ = mono_now_ms;
            }

            // FLOW[DSP-001]: Ubah data suara 24-bit menjadi angka skala penuh dan cek suara pecah
            const int32_t s24 = raw_i2s[i] >> 8;
            if (s24 >= kClipThreshold24 || s24 <= -kClipThreshold24) {
                ++blk_clips_;
            }
            if (s24 != 0 && s24 != -1) {
                ++blk_nonzero_;
            }
            const float x_norm = static_cast<float>(s24) * norm24;

            // FLOW[DSP-002]: Terapkan DC Blocker dan HPF 14 Hz, ubah ke Pascal dengan offset kalibrasi dB, lalu terapkan Filter Bobot A IEC 61672-1 dan jalur Z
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

            float pa = a_sos_[0].process(pz);
            pa = a_sos_[1].process(pa);
            pa = a_sos_[2].process(pa);
            pa = a_sos_[3].process(pa);

            const double pa2 = static_cast<double>(pa) * static_cast<double>(pa);
            const double pz2 = static_cast<double>(pz) * static_cast<double>(pz);

            blk_sum_a2_ += pa2;
            blk_sum_z2_ += pz2;
            ++blk_samples_;

            // Fast time weighting (tau = 125 ms) kept strictly separate from LAeq,125ms
            fast_energy_ += fast_alpha_ * (static_cast<float>(pa2) - fast_energy_);

            if (block_pz_ring_) {
                block_pz_ring_[fft_ring_write_] = pz;
                fft_ring_write_ = (fft_ring_write_ + 1u) & (kFftSize - 1u);
                if (fft_ring_filled_ < kFftSize) ++fft_ring_filled_;
            }

            // FLOW[ACQ-002]: Kumpulkan hasil sampling per blok 125 milidetik (6.000 sampel)
            if (blk_samples_ >= sonometri::kSamplesPerBlock125ms) {
                finalizeBlock125ms();
                if (int_blocks_ >= sonometri::kBlocksPerInterval10s) {
                    out_rec10s = finalizeInterval10s(false);
                    emitted_10s = true;
                }
            }
        }
        return emitted_10s;
    }

    // Force-finalize a partial interval (e.g., controlled stop / shutdown / flush) without zero-fill
    bool flushPartialInterval10s(sonometri::RegularRecord10s& out_rec10s) {
        if (blk_samples_ > 0u) {
            finalizeBlock125ms();
        }
        if (int_samples_ == 0u) return false;
        out_rec10s = finalizeInterval10s(true);
        return true;
    }

    LiveDisplaySnapshot liveSnapshot() const { return live_; }

    size_t copyRecentTrace(sonometri::TraceBlock125ms* out_buf, size_t max_entries) const {
        if (!out_buf || max_entries == 0u || trace_count_ == 0u) return 0u;
        const size_t n = (trace_count_ < max_entries) ? trace_count_ : max_entries;
        const size_t start = (trace_head_ + kTraceRingCapacity - n) % kTraceRingCapacity;
        for (size_t i = 0u; i < n; ++i) {
            out_buf[i] = trace_ring_[(start + i) % kTraceRingCapacity];
        }
        return n;
    }

private:
    void releaseBuffers() {
        auto freeF = [](float*& p) {
            if (!p) return;
#ifdef ESP_PLATFORM
            heap_caps_free(p);
#else
            delete[] p;
#endif
            p = nullptr;
        };
        freeF(hann_lut_);
        freeF(tw_r_);
        freeF(tw_i_);
        freeF(fft_re_);
        freeF(fft_im_);
        freeF(a_weight_lin2_);
        freeF(psd_10s_sum_);
        freeF(block_pz_ring_);
        buffers_ready_ = false;
    }

    void updateCalGain() {
        k_cal_pa_per_fs_ = k_nom_pa_per_fs_ * pow(10.0, static_cast<double>(cal_offset_db_) / 20.0);
        live_.cal_offset_db   = cal_offset_db_;
        live_.user_calibrated = user_calibrated_;
    }

    void resetBlock125ms() {
        blk_sum_a2_       = 0.0;
        blk_sum_z2_       = 0.0;
        blk_samples_      = 0u;
        blk_clips_        = 0u;
        blk_nonzero_      = 0u;
        blk_gap_          = false;
    }

    void resetInterval10s() {
        int_sum_a2_       = 0.0;
        int_sum_z2_       = 0.0;
        int_samples_      = 0u;
        int_blocks_       = 0u;
        int_clips_        = 0u;
        int_nonzero_      = 0u;
        int_gap_          = false;
        int_warmup_       = false;
        int_fft_frames_   = 0u;
        int_start_mono_s_ = 0u;
        int_start_utc_s_  = 0u;
        int_utc_valid_    = false;
        if (psd_10s_sum_) {
            memset(psd_10s_sum_, 0, kFftHalf * sizeof(float));
        }
    }

    // Compute 4096-point Hann Radix-2 FFT on latest contiguous pressure frame and accumulate into 10 s PSD
    uint16_t runBlockFftAndAccumulate() {
        if (!buffers_ready_ || fft_ring_filled_ < kFftSize) {
            return sonometri::kSentinelUnknownDomHz;
        }
        // Unwrap contiguous ring into fft_re_ and compute zero-DC mean
        const size_t w = fft_ring_write_;
        const size_t tail = kFftSize - w;
        double mean_s = 0.0;
        for (size_t i = 0u; i < tail; ++i) {
            const float v = block_pz_ring_[w + i];
            fft_re_[i] = v;
            mean_s += static_cast<double>(v);
        }
        for (size_t i = 0u; i < w; ++i) {
            const float v = block_pz_ring_[i];
            fft_re_[tail + i] = v;
            mean_s += static_cast<double>(v);
        }
        const float mean_f = static_cast<float>(mean_s / static_cast<double>(kFftSize));

        // Update 64-pt oscilloscope view & apply Hann window
        float peak_abs = 0.02f;
        float wave_tmp[kWavePoints];
        for (size_t i = 0u; i < kFftSize; ++i) {
            const float s = fft_re_[i] - mean_f;
            if ((i & 63u) == 0u) {
                const size_t wi = i >> 6;
                wave_tmp[wi] = s;
                const float a = fabsf(s);
                if (a > peak_abs) peak_abs = a;
            }
            fft_re_[i] = s * hann_lut_[i];
            fft_im_[i] = 0.0f;
        }
        for (size_t i = 0u; i < kWavePoints; ++i) {
            float nrm = wave_tmp[i] / peak_abs;
            if (nrm >  1.0f) nrm =  1.0f;
            if (nrm < -1.0f) nrm = -1.0f;
            live_.wave64[i] = static_cast<int8_t>(nrm * 120.0f);
        }

        // Bit-reversal permutation
        size_t j = 0u;
        for (size_t i = 1u; i < kFftSize; ++i) {
            size_t bit = kFftSize >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) {
                const float tr = fft_re_[i]; fft_re_[i] = fft_re_[j]; fft_re_[j] = tr;
            }
        }

        // Iterative Radix-2 FFT using precomputed twiddle LUT
        for (size_t len = 2u; len <= kFftSize; len <<= 1) {
            const size_t half = len >> 1;
            const size_t tw_step = kFftSize / len;
            for (size_t i = 0u; i < kFftSize; i += len) {
                size_t tw_idx = 0u;
                for (size_t k = 0u; k < half; ++k) {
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

        // Accumulate one-sided power spectral density (Pa^2/bin) across the 10 s window
        const float scale_sq = 2.0f / (0.375f * static_cast<float>(kFftSize) * static_cast<float>(kFftSize));
        float blk_best_score = 0.0f;
        size_t blk_best_bin  = 0u;
        double blk_sum_score = 0.0;
        const size_t bin_max = 1706u; // ~19,992 Hz

        for (size_t b = 2u; b <= bin_max; ++b) {
            const float p2 = (fft_re_[b] * fft_re_[b] + fft_im_[b] * fft_im_[b]) * scale_sq;
            psd_10s_sum_[b] += p2;
            const float sa = p2 * a_weight_lin2_[b];
            blk_sum_score += static_cast<double>(sa);
            if (sa > blk_best_score) {
                blk_best_score = sa;
                blk_best_bin   = b;
            }
        }
        ++int_fft_frames_;

        // Live 31-band 1/3-octave spectrum (20 Hz .. 20 kHz) + 22-band OLED subset + 96-pt log FFT
        // Strictly RAM-only for real-time OLED & Web display (NEVER persisted to flash/SD!)
        static constexpr float kOct31Fc[kNumOctave31] = {
            20.0f, 25.0f, 31.5f, 40.0f, 50.0f,
            63.0f, 80.0f, 100.0f, 125.0f, 160.0f, 200.0f, 250.0f, 315.0f,
            400.0f, 500.0f, 630.0f, 800.0f, 1000.0f, 1250.0f, 1600.0f, 2000.0f,
            2500.0f, 3150.0f, 4000.0f, 5000.0f, 6300.0f, 8000.0f,
            10000.0f, 12500.0f, 16000.0f, 20000.0f
        };
        const float df = static_cast<float>(sonometri::kSampleRateHz) / static_cast<float>(kFftSize);
        for (size_t bi = 0u; bi < kNumOctave31; ++bi) {
            const float f_lo = kOct31Fc[bi] * 0.8908987f; // 2^(-1/6)
            const float f_hi = kOct31Fc[bi] * 1.1224620f; // 2^(+1/6)
            size_t b0 = static_cast<size_t>(floorf(f_lo / df));
            size_t b1 = static_cast<size_t>(ceilf(f_hi / df));
            if (b0 < 2u) b0 = 2u;
            if (b1 > bin_max) b1 = bin_max;
            if (b1 < b0) b1 = b0;
            double band_pa2 = 0.0;
            for (size_t b = b0; b <= b1; ++b) {
                const float p2 = (fft_re_[b] * fft_re_[b] + fft_im_[b] * fft_im_[b]) * scale_sq;
                band_pa2 += static_cast<double>(p2 * a_weight_lin2_[b]);
            }
            float band_db = static_cast<float>(10.0 * log10((band_pa2 / kRefPressureSqPa2) + 1e-12));
            if (band_db < 20.0f) band_db = 20.0f;
            if (band_db > 125.0f) band_db = 125.0f;
            live_.oct31_db[bi] = (live_.oct31_db[bi] < 1.0f)
                                     ? band_db
                                     : (0.45f * live_.oct31_db[bi] + 0.55f * band_db);
            if (bi >= 5u && bi < 5u + kNumOctave22) {
                live_.oct22_db[bi - 5u] = live_.oct31_db[bi];
            }
        }
        // Live 96-point log-spaced FFT spectrum (20 Hz .. 20 kHz) for Web UI
        for (size_t fi = 0u; fi < kNumFftLogPts; ++fi) {
            const float t0 = static_cast<float>(fi) / static_cast<float>(kNumFftLogPts);
            const float t1 = static_cast<float>(fi + 1u) / static_cast<float>(kNumFftLogPts);
            const float f0 = 20.0f * powf(1000.0f, t0);
            const float f1 = 20.0f * powf(1000.0f, t1);
            size_t b0 = static_cast<size_t>(floorf(f0 / df));
            size_t b1 = static_cast<size_t>(ceilf(f1 / df));
            if (b0 < 2u) b0 = 2u;
            if (b1 > bin_max) b1 = bin_max;
            if (b1 < b0) b1 = b0;
            float max_pa2 = 0.0f;
            for (size_t b = b0; b <= b1; ++b) {
                const float p2 = (fft_re_[b] * fft_re_[b] + fft_im_[b] * fft_im_[b]) * scale_sq * a_weight_lin2_[b];
                if (p2 > max_pa2) max_pa2 = p2;
            }
            float f_db = static_cast<float>(10.0 * log10((static_cast<double>(max_pa2) / kRefPressureSqPa2) + 1e-12));
            if (f_db < 15.0f) f_db = 15.0f;
            if (f_db > 125.0f) f_db = 125.0f;
            live_.fft96_db[fi] = (live_.fft96_db[fi] < 1.0f)
                                     ? f_db
                                     : (0.45f * live_.fft96_db[fi] + 0.55f * f_db);
        }

        // Responsive live dominant peak frequency (with 3-point parabolic refinement) for OLED & live Web UI
        if (blk_best_bin >= 2u && blk_best_bin < bin_max) {
            const float p_m = (fft_re_[blk_best_bin - 1u] * fft_re_[blk_best_bin - 1u] +
                               fft_im_[blk_best_bin - 1u] * fft_im_[blk_best_bin - 1u]) * scale_sq * a_weight_lin2_[blk_best_bin - 1u];
            const float p_0 = blk_best_score;
            const float p_p = (fft_re_[blk_best_bin + 1u] * fft_re_[blk_best_bin + 1u] +
                               fft_im_[blk_best_bin + 1u] * fft_im_[blk_best_bin + 1u]) * scale_sq * a_weight_lin2_[blk_best_bin + 1u];
            const float lm = logf(p_m + 1e-24f);
            const float l0 = logf(p_0 + 1e-24f);
            const float lp = logf(p_p + 1e-24f);
            const float den = lm - 2.0f * l0 + lp;
            float delta = 0.0f;
            if (fabsf(den) > 1e-6f) {
                delta = 0.5f * (lm - lp) / den;
                if (delta >  0.5f) delta =  0.5f;
                if (delta < -0.5f) delta = -0.5f;
            }
            const float tone_spl_live = static_cast<float>(10.0 * log10((blk_best_score / kRefPressureSqPa2) + 1e-12));
            live_.live_peak_hz = (tone_spl_live >= 15.0f) ? ((static_cast<float>(blk_best_bin) + delta) * df) : 0.0f;
        } else {
            live_.live_peak_hz = 0.0f;
        }

        // Lightweight block-level tonal indicator for 125 ms trace (prominence over mean)
        const double mean_sa = blk_sum_score / static_cast<double>(bin_max - 1u);
        const float prom_db  = (mean_sa > 0.0) ? static_cast<float>(10.0 * log10((blk_best_score / mean_sa) + 1e-12)) : 0.0f;
        const float tone_spl = static_cast<float>(10.0 * log10((blk_best_score / kRefPressureSqPa2) + 1e-12));
        if (blk_best_bin >= 2u && prom_db >= 6.0f && tone_spl >= kDomMinToneSplDb) {
            return sonometri_codec::hzToU16(live_.live_peak_hz > 0.0f ? live_.live_peak_hz : (static_cast<float>(blk_best_bin) * df), true);
        }
        return sonometri::kSentinelUnknownDomHz;
    }

    // FLOW[DSP-005]: Hitung frekuensi suara paling kuat dari spektrum FFT 4096 titik selama 10 detik
    // Selects dominant frequency from 10 s aggregated PSD energy (NOT average of Hz numbers!).
    // Returns kSentinelUnknownDomHz (0xFFFF) when spectrum is broadband/flat or below noise floor.
    uint16_t extractDominantHz10s(bool& out_dom_valid) const {
        out_dom_valid = false;
        if (!buffers_ready_ || int_fft_frames_ == 0u) {
            return sonometri::kSentinelUnknownDomHz;
        }
        const float inv_frames = 1.0f / static_cast<float>(int_fft_frames_);
        const size_t bin_min = 2u;    // 23.4 Hz
        const size_t bin_max = 1706u; // 19,992 Hz

        // Find maximum A-weighted aggregated spectral bin and estimate robust background via trimmed mean/median proxy
        float  best_sa  = 0.0f;
        size_t best_bin = 0u;
        double total_sa = 0.0;
        const size_t n_bins = bin_max - bin_min + 1u;

        // Histogram-based median estimate in 1 dB bins (-140..+140 dB) -> O(N), zero heap allocation!
        uint16_t db_hist[281]{};
        for (size_t b = bin_min; b <= bin_max; ++b) {
            const float p_avg = psd_10s_sum_[b] * inv_frames;
            const float sa    = p_avg * a_weight_lin2_[b];
            total_sa += static_cast<double>(sa);
            if (sa > best_sa) {
                best_sa  = sa;
                best_bin = b;
            }
            const float db_bin = 10.0f * log10f((sa / static_cast<float>(kRefPressureSqPa2)) + 1e-18f);
            int idx = static_cast<int>(floorf(db_bin)) + 140;
            if (idx < 0) idx = 0;
            if (idx > 280) idx = 280;
            ++db_hist[idx];
        }

        // Locate 50th percentile (median) bin level in dB
        size_t acc = 0u;
        int median_idx = 0;
        const size_t half_bins = n_bins / 2u;
        for (int i = 0; i <= 280; ++i) {
            acc += db_hist[i];
            if (acc >= half_bins) {
                median_idx = i;
                break;
            }
        }
        const float median_db = static_cast<float>(median_idx - 140);

        if (best_bin < bin_min + 1u || best_bin >= bin_max) {
            return sonometri::kSentinelUnknownDomHz;
        }

        // Main-lobe 3-bin tone energy (prevents scalloping loss) & prominence over median + local neighborhood
        const float p_m = psd_10s_sum_[best_bin - 1u] * inv_frames;
        const float p_0 = psd_10s_sum_[best_bin]      * inv_frames;
        const float p_p = psd_10s_sum_[best_bin + 1u] * inv_frames;
        const float tone_spl_db = 10.0f * log10f(((p_m + p_0 + p_p) / static_cast<float>(kRefPressureSqPa2)) + 1e-18f);
        const float peak_bin_db = 10.0f * log10f((best_sa / static_cast<float>(kRefPressureSqPa2)) + 1e-18f);
        const float prominence_over_median_db = peak_bin_db - median_db;

        // Local contrast check (+/- 16 bins excluding +/- 3 bin Hann main lobe): rejects pink-noise slope!
        double local_sum = 0.0;
        size_t local_cnt = 0u;
        const size_t lo = (best_bin > 18u) ? (best_bin - 18u) : bin_min;
        const size_t hi = (best_bin + 18u <= bin_max) ? (best_bin + 18u) : bin_max;
        for (size_t b = lo; b <= hi; ++b) {
            if (b + 3u >= best_bin && b <= best_bin + 3u) continue;
            local_sum += static_cast<double>(psd_10s_sum_[b] * inv_frames * a_weight_lin2_[b]);
            ++local_cnt;
        }
        const double local_avg = (local_cnt > 0u) ? (local_sum / static_cast<double>(local_cnt)) : 0.0;
        const float local_snr_db = static_cast<float>(10.0 * log10((best_sa / (local_avg + 1e-24)) + 1e-12));

        // Require BOTH global prominence AND local narrowband SNR (cleanly rejects white & pink noise!)
        if (tone_spl_db < kDomMinToneSplDb ||
            prominence_over_median_db < kDomProminenceMinDb ||
            local_snr_db < kDomProminenceMinDb ||
            total_sa <= 0.0) {
            return sonometri::kSentinelUnknownDomHz;
        }

        // 3-point log-parabolic peak interpolation within bin grid
        const float lm = logf(p_m + 1e-24f);
        const float l0 = logf(p_0 + 1e-24f);
        const float lp = logf(p_p + 1e-24f);
        const float denom = lm - 2.0f * l0 + lp;
        float delta = 0.0f;
        if (fabsf(denom) > 1e-6f) {
            delta = 0.5f * (lm - lp) / denom;
            if (delta >  0.5f) delta =  0.5f;
            if (delta < -0.5f) delta = -0.5f;
        }
        const float df = static_cast<float>(sonometri::kSampleRateHz) / static_cast<float>(kFftSize);
        const float refined_hz = (static_cast<float>(best_bin) + delta) * df;

        out_dom_valid = (refined_hz >= 20.0f && refined_hz <= 20000.0f);
        return sonometri_codec::hzToU16(refined_hz, out_dom_valid);
    }

    // FLOW[DSP-003]: Hitung energi blok 125 milidetik dan simpan trace sementara di RAM
    void finalizeBlock125ms() {
        const bool is_warmup = (total_blocks_since_boot_ < sonometri::kWarmupBlocksAfterBoot);
        const double inv_n = (blk_samples_ > 0u) ? (1.0 / static_cast<double>(blk_samples_)) : 0.0;
        const float laeq_125 = (blk_samples_ > 0u)
                                   ? static_cast<float>(10.0 * log10((blk_sum_a2_ * inv_n / kRefPressureSqPa2) + 1e-12))
                                   : -120.0f;
        const float lzeq_125 = (blk_samples_ > 0u)
                                   ? static_cast<float>(10.0 * log10((blk_sum_z2_ * inv_n / kRefPressureSqPa2) + 1e-12))
                                   : -120.0f;
        const float laf_now = static_cast<float>(10.0 * log10((static_cast<double>(fast_energy_) / kRefPressureSqPa2) + 1e-12));

        const uint16_t blk_dom_hz = runBlockFftAndAccumulate();

        uint8_t blk_flags = (blk_samples_ > 0u) ? sonometri::kFlagValid : 0u;
        if (blk_samples_ != sonometri::kSamplesPerBlock125ms) blk_flags |= sonometri::kFlagPartial;
        if (is_warmup)  blk_flags |= sonometri::kFlagWarmup;
        if (blk_clips_ > 0u) blk_flags |= sonometri::kFlagClipping;
        if (blk_gap_)   blk_flags |= sonometri::kFlagGapOverrun;
        if (blk_dom_hz != sonometri::kSentinelUnknownDomHz) blk_flags |= sonometri::kFlagDomValid;

        // Store into bounded 30-second RAM trace ring (overwrite oldest — never grows!)
        sonometri::TraceBlock125ms tr{};
        tr.boot_session_id  = boot_session_id_;
        tr.block_index      = total_blocks_since_boot_;
        tr.mono_start_ms    = blk_start_mono_ms_;
        tr.sample_count     = blk_samples_;
        tr.energy_a_pa2_sum = static_cast<float>(blk_sum_a2_);
        tr.energy_z_pa2_sum = static_cast<float>(blk_sum_z2_);
        tr.laeq_125ms_dba   = laeq_125;
        tr.lzeq_125ms_dbz   = lzeq_125;
        tr.laf_125ms_dba    = laf_now;
        tr.dom_block_hz     = blk_dom_hz;
        tr.flags            = blk_flags;
        trace_ring_[trace_head_] = tr;
        trace_head_ = (trace_head_ + 1u) % kTraceRingCapacity;
        if (trace_count_ < kTraceRingCapacity) ++trace_count_;

        // Accumulate energy & sample count into 10-second interval (NEVER average dB!)
        int_sum_a2_  += blk_sum_a2_;
        int_sum_z2_  += blk_sum_z2_;
        int_samples_ += blk_samples_;
        int_clips_   += blk_clips_;
        int_nonzero_ += blk_nonzero_;
        if (is_warmup) int_warmup_ = true;
        if (blk_gap_)  int_gap_    = true;
        ++int_blocks_;
        ++total_blocks_since_boot_;

        // Update live display snapshot
        live_.laeq_125ms_dba    = laeq_125;
        live_.lzeq_125ms_dbz    = lzeq_125;
        live_.laf_dba           = laf_now;
        live_.live_dom_hz       = blk_dom_hz;
        live_.blocks_in_window  = int_blocks_;
        live_.samples_in_window = int_samples_;
        live_.clipping_now      = (blk_clips_ > 0u);
        live_.signal_ok         = (blk_samples_ > 0u && blk_nonzero_ > (blk_samples_ / 20u));

        resetBlock125ms();
    }

    // FLOW[DSP-004]: Gabungkan energi 80 blok menjadi LAeq dan LZeq 10 detik (IEC 61672-1)
    sonometri::RegularRecord10s finalizeInterval10s(bool forced_partial) {
        sonometri::RegularRecord10s rec{};
        rec.interval_start_s = int_utc_valid_ ? int_start_utc_s_ : int_start_mono_s_;
        rec.sample_count     = int_samples_;

        // FLOW[DSP-006]: Tentukan status validasi data 10 detik lengkap atau sebagian
        uint8_t flags = 0u;
        if (int_utc_valid_) flags |= sonometri::kFlagUtcValid;
        if (int_warmup_)    flags |= sonometri::kFlagWarmup;
        if (int_clips_ > 0u) flags |= sonometri::kFlagClipping;
        if (int_gap_)       flags |= sonometri::kFlagGapOverrun;

        if (int_samples_ > 0u) {
            const double inv_n = 1.0 / static_cast<double>(int_samples_);
            const double laeq_10s = 10.0 * log10((int_sum_a2_ * inv_n / kRefPressureSqPa2) + 1e-12);
            const double lzeq_10s = 10.0 * log10((int_sum_z2_ * inv_n / kRefPressureSqPa2) + 1e-12);

            bool dom_valid = false;
            const uint16_t dom_hz = extractDominantHz10s(dom_valid);

            flags |= sonometri::kFlagValid;
            if (forced_partial || int_blocks_ != sonometri::kBlocksPerInterval10s ||
                int_samples_ != sonometri::kSamplesPerInterval10s) {
                flags |= sonometri::kFlagPartial;
            }
            if (dom_valid) flags |= sonometri::kFlagDomValid;

            rec.laeq_10s_cdb = sonometri_codec::dbToCentiDb(laeq_10s, true);
            rec.lzeq_10s_cdb = sonometri_codec::dbToCentiDb(lzeq_10s, true);
            rec.dom_hz       = dom_hz;
            rec.flags        = flags;

            live_.last_laeq_10s_dba = static_cast<float>(laeq_10s);
            live_.last_lzeq_10s_dbz = static_cast<float>(lzeq_10s);
            live_.last_dom_hz_10s   = dom_hz;
        } else {
            flags |= sonometri::kFlagPartial;
            rec.laeq_10s_cdb = sonometri::kSentinelInvalidCentiDb;
            rec.lzeq_10s_cdb = sonometri::kSentinelInvalidCentiDb;
            rec.dom_hz       = sonometri::kSentinelUnknownDomHz;
            rec.flags        = flags;
        }

        resetInterval10s();
        return rec;
    }

    uint32_t boot_session_id_ = 1u;
    double   sens_dbfs_       = kInmp441SensDbfs94;
    double   k_nom_pa_per_fs_ = 19.95262315;
    double   k_cal_pa_per_fs_ = 19.95262315;
    float    cal_offset_db_   = 0.0f;
    bool     user_calibrated_ = false;

    BiquadSosF32 hp14_sos_[2]{};
    BiquadSosF32 a_sos_[4]{};
    float  fast_alpha_  = 0.0f;
    float  fast_energy_ = 0.0f;
    float  dc_est_      = 0.0f;
    bool   dc_est_init_ = false;

    // 125 ms block accumulators
    double   blk_sum_a2_        = 0.0;
    double   blk_sum_z2_        = 0.0;
    uint32_t blk_samples_       = 0u;
    uint32_t blk_clips_         = 0u;
    uint32_t blk_nonzero_       = 0u;
    uint32_t blk_start_mono_ms_ = 0u;
    bool     blk_gap_           = false;

    // 10 s interval accumulators (80 blocks)
    double   int_sum_a2_        = 0.0;
    double   int_sum_z2_        = 0.0;
    uint32_t int_samples_       = 0u;
    uint32_t int_blocks_        = 0u;
    uint32_t int_clips_         = 0u;
    uint32_t int_nonzero_       = 0u;
    uint32_t int_fft_frames_    = 0u;
    uint32_t int_start_mono_s_  = 0u;
    uint32_t int_start_utc_s_   = 0u;
    bool     int_utc_valid_     = false;
    bool     int_gap_           = false;
    bool     int_warmup_        = false;
    uint32_t total_blocks_since_boot_ = 0u;

    // Static-lifetime spectral buffers (allocated once in initBuffers(), zero audio-loop alloc!)
    float* hann_lut_       = nullptr;
    float* tw_r_           = nullptr;
    float* tw_i_           = nullptr;
    float* fft_re_         = nullptr;
    float* fft_im_         = nullptr;
    float* a_weight_lin2_  = nullptr;
    float* psd_10s_sum_    = nullptr;
    float* block_pz_ring_  = nullptr;
    size_t fft_ring_write_  = 0u;
    size_t fft_ring_filled_ = 0u;
    bool   buffers_ready_   = false;

    // Bounded 30-second diagnostic trace ring
    sonometri::TraceBlock125ms trace_ring_[kTraceRingCapacity]{};
    size_t trace_head_  = 0u;
    size_t trace_count_ = 0u;

    LiveDisplaySnapshot live_{};
};

} // namespace sonometri_dsp
