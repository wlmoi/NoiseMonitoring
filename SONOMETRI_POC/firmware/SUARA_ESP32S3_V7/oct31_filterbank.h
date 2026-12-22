#pragma once
// ============================================================================
// oct31_filterbank.h — Base-2 Time-Domain 1/3-Octave Filter Bank
// ============================================================================
// Target      : ESP32-S3 (ESP-IDF / Arduino ESP32 core, -O3, Hardware FPU)
// Sample Rate : 48,000 Hz continuous multi-rate streaming (Exact Base-2, G = 2)
// Bands       : 30 bands from ~19.69 Hz (m=9) to 16,000 Hz (m=0); 1000 Hz exact @ m=4
// Memory      : Zero heap (no malloc/new/vector). Coeffs in Flash (constexpr).
//               sizeof(Oct31FilterBank<false>) < 2.2 KB SRAM!
//               sizeof(Oct31FilterBank<true>)  < 4.2 KB SRAM (simultaneous dBZ + dBA)!
// ============================================================================

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <type_traits>

#include "oct31_coeffs_gen.h"

namespace oct31 {

static constexpr double kRefPressurePa   = 20.0e-6;
static constexpr double kRefPressureSq   = kRefPressurePa * kRefPressurePa; // 4e-10 Pa^2
static constexpr float  kFlushToZeroEps  = 1.0e-20f;
static constexpr float  kMinDisplayDb    = -20.0f;
static constexpr size_t kDefaultChunkLen = 100u; // Divides 125 ms (6000) and 1 s (48000) evenly

enum class WeightingMode : uint8_t {
    Z_FLAT     = 0u, // Flat unweighted input -> dBZ bands
    A_WEIGHTED = 1u  // IEC 61672-1 A-weighted input -> dBA bands
};

enum class ReadMode : uint8_t {
    LEQ_WINDOW = 0u, // True linear-energy equivalent level over accumulated window
    SLOW_1S    = 1u  // Exponential time-weighted Slow (tau = 1.0 s) — steady at 20..31.5 Hz
};

struct BiquadState {
    float z1 = 0.0f;
    float z2 = 0.0f;
};

static inline __attribute__((always_inline)) float flushSubnormal(float v) {
    return (fabsf(v) < kFlushToZeroEps) ? 0.0f : v;
}

// Direct Form II Transposed biquad step with subnormal flush-to-zero guard
static inline __attribute__((always_inline)) float processBiquadDf2t(
    float x,
    const BiquadCoeffs& c,
    BiquadState& st) {
    const float y = c.b0 * x + st.z1;
    st.z1 = flushSubnormal(c.b1 * x - c.a1 * y + st.z2);
    st.z2 = flushSubnormal(c.b2 * x - c.a2 * y);
    return y;
}

// Precomputed Slow (tau = 1.0 s) per-octave exponential smoothing alpha:
// alpha_m = 1 - exp(-1 / (1.0 * fs_m)), where fs_m = 48000 / 2^m
static constexpr float kSlowAlphaPerOct[kNumOctaves] = {
    2.0833116e-05f, // m = 0 (48000.00 Hz)
    4.1665798e-05f, // m = 1 (24000.00 Hz)
    8.3329861e-05f, // m = 2 (12000.00 Hz)
    1.6665278e-04f, // m = 3 ( 6000.00 Hz)
    3.3327779e-04f, // m = 4 ( 3000.00 Hz)
    6.6644449e-04f, // m = 5 ( 1500.00 Hz)
    1.3324450e-03f, // m = 6 (  750.00 Hz)
    2.6631147e-03f, // m = 7 (  375.00 Hz)
    5.3191490e-03f, // m = 8 (  187.50 Hz)
    1.0609964e-02f  // m = 9 (   93.75 Hz)
};

// Encapsulated single filter-bank state (reused for Z-bank and optional A-bank)
struct BankCoreState {
    BiquadState decim_st[kNumOctaves - 1u][kLpfSections];
    BiquadState bp_st[kNumBands][kBpSections];

    // Two-tier accumulators: float inside chunk -> double across long integration windows
    double   total_sum_sq[kNumBands];
    uint64_t total_count[kNumBands];

    // Slow 1 s exponential energy (Pa^2) and last valid dB guard
    float    slow_energy[kNumBands];
    float    last_valid_db[kNumBands];
    bool     has_valid[kNumBands];

    void resetAll() {
        for (uint8_t m = 0u; m < kNumOctaves - 1u; ++m) {
            for (uint8_t s = 0u; s < kLpfSections; ++s) {
                decim_st[m][s] = BiquadState{};
            }
        }
        for (uint8_t b = 0u; b < kNumBands; ++b) {
            for (uint8_t s = 0u; s < kBpSections; ++s) {
                bp_st[b][s] = BiquadState{};
            }
        }
        resetAccumulators();
        for (uint8_t b = 0u; b < kNumBands; ++b) {
            slow_energy[b]   = 0.0f;
            last_valid_db[b] = kMinDisplayDb;
            has_valid[b]     = false;
        }
    }

    void resetAccumulators() {
        for (uint8_t b = 0u; b < kNumBands; ++b) {
            total_sum_sq[b] = 0.0;
            total_count[b]  = 0ULL;
        }
    }

    // Feed 1 sample at 48 kHz into the 10-octave multi-rate ladder and update chunk buffers
    inline __attribute__((always_inline)) void processOneSample(
        float sig,
        uint32_t sample_idx,
        float chunk_sum_sq[kNumBands],
        uint32_t chunk_count[kNumBands]) {
        for (uint8_t m = 0u; m < kNumOctaves; ++m) {
            const uint8_t base_band = static_cast<uint8_t>((kNumOctaves - 1u - m) * kBandsPerOct);
            const float slow_alpha  = kSlowAlphaPerOct[m];

            // Run 3 bandpass filters (3 biquads each) for octave m
            for (uint8_t j = 0u; j < kBandsPerOct; ++j) {
                const uint8_t b = static_cast<uint8_t>(base_band + j);
                float y = processBiquadDf2t(sig, kBandpassSos[j][0], bp_st[b][0]);
                y       = processBiquadDf2t(y,   kBandpassSos[j][1], bp_st[b][1]);
                y       = processBiquadDf2t(y,   kBandpassSos[j][2], bp_st[b][2]);
                const float y2 = y * y;
                chunk_sum_sq[b] += y2;
                chunk_count[b]  += 1u;

                // Update Slow (tau = 1.0 s) exponential detector at octave m's exact rate
                slow_energy[b] = flushSubnormal(slow_energy[b] + slow_alpha * (y2 - slow_energy[b]));
            }

            // Band 31 (index 30, 20 kHz) runs directly at full 48 kHz rate (m = 0)
            if (m == 0u && kNumBands >= 31u) {
                constexpr uint8_t b30 = 30u;
                float y = processBiquadDf2t(sig, kBand20kSos[0], bp_st[b30][0]);
                y       = processBiquadDf2t(y,   kBand20kSos[1], bp_st[b30][1]);
                y       = processBiquadDf2t(y,   kBand20kSos[2], bp_st[b30][2]);
                const float y2 = y * y;
                chunk_sum_sq[b30] += y2;
                chunk_count[b30]  += 1u;
                slow_energy[b30] = flushSubnormal(slow_energy[b30] + slow_alpha * (y2 - slow_energy[b30]));
            }

            if (m < (kNumOctaves - 1u)) {
                // Anti-aliasing LPF (4 biquads) before ÷2 decimation
                sig = processBiquadDf2t(sig, kDecimLpfSos[0], decim_st[m][0]);
                sig = processBiquadDf2t(sig, kDecimLpfSos[1], decim_st[m][1]);
                sig = processBiquadDf2t(sig, kDecimLpfSos[2], decim_st[m][2]);
                sig = processBiquadDf2t(sig, kDecimLpfSos[3], decim_st[m][3]);

                // Overflow-safe bitwise decimation check (no modulo '%'):
                // Advance to octave m+1 only when sample_idx is a multiple of 2^(m+1)
                const uint32_t mask = (1u << (m + 1u)) - 1u;
                if ((sample_idx & mask) != 0u) {
                    break;
                }
            }
        }
    }

    void commitChunk(const float chunk_sum_sq[kNumBands], const uint32_t chunk_count[kNumBands]) {
        for (uint8_t b = 0u; b < kNumBands; ++b) {
            if (chunk_count[b] > 0u) {
                total_sum_sq[b] += static_cast<double>(chunk_sum_sq[b]);
                total_count[b]  += static_cast<uint64_t>(chunk_count[b]);
            }
        }
    }

    // Read 30 bands in dB SPL (re 20 uPa). Guards count == 0 by preserving last_valid_db.
    void getBandsDb(float out_db[kNumBands],
                    ReadMode mode = ReadMode::LEQ_WINDOW,
                    bool* out_valid = nullptr) {
        for (uint8_t b = 0u; b < kNumBands; ++b) {
            bool valid = false;
            double mean_sq = 0.0;
            if (mode == ReadMode::SLOW_1S) {
                valid = (total_count[b] > 0ULL) || has_valid[b];
                mean_sq = static_cast<double>(slow_energy[b]);
            } else {
                if (total_count[b] > 0ULL) {
                    valid = true;
                    mean_sq = total_sum_sq[b] / static_cast<double>(total_count[b]);
                }
            }

            if (valid) {
                float db = static_cast<float>(10.0 * log10((mean_sq / kRefPressureSq) + 1.0e-18));
                if (db < kMinDisplayDb) db = kMinDisplayDb;
                last_valid_db[b] = db;
                has_valid[b]     = true;
                out_db[b]        = db;
            } else {
                out_db[b] = last_valid_db[b];
            }
            if (out_valid) {
                out_valid[b] = valid;
            }
        }
    }

    void getSampleCounts(uint64_t out_counts[kNumBands]) const {
        memcpy(out_counts, total_count, sizeof(total_count));
    }
};

// Empty state helper when DualBank == false (adds 0 bytes to single-bank instance)
struct EmptyBankState {};

template <bool DualBank = false>
class Oct31FilterBank {
public:
    Oct31FilterBank() { init(); }

    // Initialize / reset filter states, optional DC-blocker, calibration gain (Pa per input unit),
    // and single-bank weighting mode (ignored when DualBank == true, which outputs both Z and A).
    void init(float cal_gain = 1.0f,
              bool enable_dc_blocker = true,
              WeightingMode single_mode = WeightingMode::Z_FLAT) {
        cal_gain_          = cal_gain;
        cal_offset_mult_   = 1.0f;
        enable_dc_blocker_ = enable_dc_blocker;
        single_mode_       = single_mode;
        sample_counter_    = 0u;
        dc_st_ = BiquadState{};
        for (uint8_t s = 0u; s < kAWeightSec; ++s) {
            a_weight_st_[s] = BiquadState{};
        }
        primary_bank_.resetAll();
        if constexpr (DualBank) {
            a_bank_.resetAll();
        }
    }

    // Set calibration gain directly in Pa / input_unit (e.g., Pa/LSB or Pa/FS)
    void setCalGain(float cal_gain) { cal_gain_ = cal_gain; }

    // Apply calibration offset in dB (e.g., -12.5 dB from Class 1 SLM lab calibration)
    void setCalibrationOffsetDb(float offset_db) {
        cal_offset_mult_ = powf(10.0f, offset_db * 0.05f);
    }

    void setDcBlockerEnabled(bool enabled) { enable_dc_blocker_ = enabled; }

    // Process a small continuous 48 kHz audio chunk (e.g., 100 or 120 samples).
    // Stack-only local chunk accumulators keep SRAM footprint minimal and avoid double in hot loop.
    void processChunk(const float* samples, size_t n_samples) {
        if (!samples || n_samples == 0u) return;

        float    chunk_sum_z[kNumBands] = {};
        uint32_t chunk_cnt_z[kNumBands] = {};
        float    chunk_sum_a[kNumBands] = {};
        uint32_t chunk_cnt_a[kNumBands] = {};

        const float total_scale = cal_gain_ * cal_offset_mult_;

        for (size_t i = 0u; i < n_samples; ++i) {
            float x = samples[i] * total_scale;

            if (enable_dc_blocker_) {
                x = processBiquadDf2t(x, kDcBlockerSos[0], dc_st_);
            }

            if constexpr (DualBank) {
                // Branch 1: Flat unweighted -> dBZ bank
                primary_bank_.processOneSample(x, sample_counter_, chunk_sum_z, chunk_cnt_z);

                // Branch 2: True IEC 61672-1 4-SOS A-weighting -> dBA bank (no band-offset approx!)
                float xa = processBiquadDf2t(x,  kAWeightSos[0], a_weight_st_[0]);
                xa       = processBiquadDf2t(xa, kAWeightSos[1], a_weight_st_[1]);
                xa       = processBiquadDf2t(xa, kAWeightSos[2], a_weight_st_[2]);
                xa       = processBiquadDf2t(xa, kAWeightSos[3], a_weight_st_[3]);
                a_bank_.processOneSample(xa, sample_counter_, chunk_sum_a, chunk_cnt_a);
            } else {
                if (single_mode_ == WeightingMode::A_WEIGHTED) {
                    x = processBiquadDf2t(x, kAWeightSos[0], a_weight_st_[0]);
                    x = processBiquadDf2t(x, kAWeightSos[1], a_weight_st_[1]);
                    x = processBiquadDf2t(x, kAWeightSos[2], a_weight_st_[2]);
                    x = processBiquadDf2t(x, kAWeightSos[3], a_weight_st_[3]);
                }
                primary_bank_.processOneSample(x, sample_counter_, chunk_sum_z, chunk_cnt_z);
            }

            ++sample_counter_;
        }

        primary_bank_.commitChunk(chunk_sum_z, chunk_cnt_z);
        if constexpr (DualBank) {
            a_bank_.commitChunk(chunk_sum_a, chunk_cnt_a);
        }
    }

    // Convenience overload for raw signed 32-bit I2S words (e.g., INMP441 24-bit left-justified)
    void processChunkInt32(const int32_t* raw_i2s, size_t n_samples, uint8_t right_shift = 8u) {
        if (!raw_i2s || n_samples == 0u) return;
        constexpr size_t kStep = 120u;
        float tmp[kStep];
        size_t pos = 0u;
        while (pos < n_samples) {
            const size_t n = (n_samples - pos > kStep) ? kStep : (n_samples - pos);
            for (size_t i = 0u; i < n; ++i) {
                tmp[i] = static_cast<float>(raw_i2s[pos + i] >> right_shift);
            }
            processChunk(tmp, n);
            pos += n;
        }
    }

    // Read primary bank dB (dBZ in DualBank or Z_FLAT mode; dBA in A_WEIGHTED mode)
    void getBandsDb(float out_db[kNumBands],
                    ReadMode mode = ReadMode::LEQ_WINDOW,
                    bool* out_valid = nullptr) {
        primary_bank_.getBandsDb(out_db, mode, out_valid);
    }

    // Dual-bank helper: read both dBZ and dBA bands simultaneously
    template <bool D = DualBank, typename = typename std::enable_if<D>::type>
    void getDualBandsDb(float out_dbz[kNumBands],
                        float out_dba[kNumBands],
                        ReadMode mode = ReadMode::LEQ_WINDOW,
                        bool* out_valid = nullptr) {
        primary_bank_.getBandsDb(out_dbz, mode, out_valid);
        a_bank_.getBandsDb(out_dba, mode, nullptr);
    }

    void resetAccumulators() {
        primary_bank_.resetAccumulators();
        if constexpr (DualBank) {
            a_bank_.resetAccumulators();
        }
    }

    void getSampleCounts(uint64_t out_counts[kNumBands]) const {
        primary_bank_.getSampleCounts(out_counts);
    }

    uint32_t getSampleCounter() const { return sample_counter_; }

    static constexpr float getBandCenterHz(uint8_t band_idx) {
        return (band_idx < kNumBands) ? kBandCenterHz[band_idx] : 0.0f;
    }

private:
    float         cal_gain_          = 1.0f;
    float         cal_offset_mult_   = 1.0f;
    uint32_t      sample_counter_    = 0u;
    bool          enable_dc_blocker_ = true;
    WeightingMode single_mode_       = WeightingMode::Z_FLAT;
    BiquadState   dc_st_{};
    BiquadState   a_weight_st_[kAWeightSec]{};
    BankCoreState primary_bank_{};
    typename std::conditional<DualBank, BankCoreState, EmptyBankState>::type a_bank_{};
};

} // namespace oct31

/*
 * ============================================================================
 * FREERTOS DUAL-CORE CONCURRENCY PATTERN (ESP32-S3)
 * ============================================================================
 *   // Shared snapshot (double-buffered or guarded by spinlock portMUX_TYPE)
 *   struct BandSnapshot {
 *       float dbz[oct31::kNumBands];
 *       float dba[oct31::kNumBands];
 *       uint32_t seq;
 *   };
 *
 *   // Core 1 (High Priority, e.g. prio 5): Real-time Audio + DSP ONLY
 *   // - Read 100 samples (2.083 ms) from I2S DMA (NO Serial.printf / Wi-Fi / SD I/O here!)
 *   // - Call filterbank.processChunk(chunk, 100);
 *   // - Every 60 chunks (125 ms) or 480 chunks (1 s) or 28800 chunks (60 s):
 *   //     filterbank.getBandsDb(...);
 *   //     filterbank.resetAccumulators();
 *   //     portENTER_CRITICAL(&snapMux); sharedSnap = localSnap; portEXIT_CRITICAL(&snapMux);
 *
 *   // Core 0 (Lower Priority, e.g. prio 2): Wi-Fi / HTTPS / MQTT / microSD / OLED
 *   // - Copy sharedSnap under portENTER_CRITICAL(&snapMux) (< 2 us), then format JSON / draw OLED.
 * ============================================================================
 */
