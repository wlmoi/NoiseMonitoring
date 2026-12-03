#ifndef SUARA_OCTAVE_ANALYZER_H
#define SUARA_OCTAVE_ANALYZER_H

#include "suara_common_types.h"
#include "acoustic_math.h"
#include "octave_coeffs.h"
#include "weighting_coeffs.h"

namespace suara {

// ============================================================================
// 31-Band 1/3-Octave Real-Time Multirate Analyzer (20 Hz .. 20 kHz)
// ============================================================================
// - Exact base-10 IEC 61260-1 frequencies: G = 10^(3/10), fc = 1000 * G^(k/3)
// - Shared 6-stage continuous 2x decimation tree (48k -> 24k -> 12k -> 6k ->
//   3k -> 1.5k -> 750 Hz), >90 dB anti-aliasing stopband rejection
// - Continuous 6th-order (3-SOS) Butterworth bandpass filter per band
// - Zero filter-state resets between blocks (continuous streaming!)
// - Double-precision energy integrators for 1s, 60s, and session Leq + max hold
// - Explicitly distinguishes validated 63 Hz-8 kHz hardware range from extended
//   20-50 Hz & 10-20 kHz bands
// - Computes band-summed total ONLY as a labeled diagnostic cross-check
// ============================================================================
class OctaveAnalyzer {
public:
    static constexpr size_t kSub1sSlots = 94;  // ~94 * 512 / 48000 = 1.0027 s
    static constexpr size_t kSec60Slots = 60;  // 60 x 1-second buckets

    OctaveAnalyzer();

    void init(double sample_rate_hz = static_cast<double>(kSampleRateHz));
    void reset();
    void reset_max_hold();

    // Process calibrated broadband Z-weighted pressure block [Pa]
    // settling=true keeps decimator & bandpass filter states evolving without contaminating accumulators
    void process_block(const double* p_z, size_t count, bool settling);

    // Hardware-FPU / ESP-DSP accelerated float32 block path (accumulates into double Leq sums!)
    void process_block_f32(const float* p_z, size_t count, bool settling);

    // Build snapshot; pass broadband LZeq_1s to compute diagnostic cross-check residual
    OctaveSpectrumSnapshot snapshot(double broadband_lzeq_1s_db = NAN) const;

    // Access static 31-band verification registry
    static const OctaveBandInfo* band_registry() { return coeffs::kOctaveBandRegistry; }
    static const OctaveBandInfo& band_info(size_t idx) { return coeffs::kOctaveBandRegistry[idx]; }

    // Evaluate analytical cascaded magnitude response (decimators + bandpass) of a single band
    double band_analytical_response_db(size_t band_idx, double f_hz) const;

private:
    void commit_1s_bucket();

    double              fs_hz_;
    math::BiquadCascade decimators_[coeffs::kDecimationStageCount];
    uint8_t             decim_phase_[coeffs::kDecimationStageCount];
    math::BiquadCascade band_filters_[kOctaveBandCount];

    // Preallocated float32 stage & scratch buffers for ESP-DSP dsps_biquad_f32 (zero heap alloc!)
    float               stage_buf_f32_[coeffs::kDecimationStageCount + 1][kBlockSizeSamples];
    float               decim_tmp_f32_[kBlockSizeSamples];
    float               band_tmp_f32_[kBlockSizeSamples];
    size_t              stage_len_[coeffs::kDecimationStageCount + 1];

    // Rolling 1-second ring buffer (per-block sums)
    double              ring_1s_sum_sq_[kSub1sSlots][kOctaveBandCount];
    uint32_t            ring_1s_counts_[kSub1sSlots][kOctaveBandCount];
    size_t              ring_1s_head_;
    double              rolling_1s_sum_sq_[kOctaveBandCount];
    uint32_t            rolling_1s_counts_[kOctaveBandCount];

    // Current 1-second sub-accumulator -> rolls into 60-second ring every 48000 input samples
    double              cur_1s_sum_sq_[kOctaveBandCount];
    uint32_t            cur_1s_counts_[kOctaveBandCount];
    uint32_t            cur_1s_input_samples_;

    // Rolling 60-second ring buffer (1-second buckets)
    double              ring_60s_sum_sq_[kSec60Slots][kOctaveBandCount];
    uint32_t            ring_60s_counts_[kSec60Slots][kOctaveBandCount];
    size_t              ring_60s_head_;
    double              rolling_60s_sum_sq_[kOctaveBandCount];
    uint32_t            rolling_60s_counts_[kOctaveBandCount];

    // Session-wide double-precision energy accumulators
    double              session_sum_sq_[kOctaveBandCount];
    uint64_t            session_counts_[kOctaveBandCount];

    // Max hold (1s Leq per band)
    double              max_hold_z_db_[kOctaveBandCount];
    bool                has_valid_data_;
};

} // namespace suara

#endif // SUARA_OCTAVE_ANALYZER_H
