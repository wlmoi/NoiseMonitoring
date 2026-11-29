#ifndef SUARA_TIME_WEIGHTING_H
#define SUARA_TIME_WEIGHTING_H

#include "suara_common_types.h"
#include "acoustic_math.h"

namespace suara {

// ============================================================================
// Exponential Time Weighting (Fast 125 ms / Slow 1000 ms) & Peak Detector
// ============================================================================
// Implements IEC 61672-1 exponential squared-pressure integration:
//   y[n] = alpha * y[n-1] + (1 - alpha) * p[n]^2
//   alpha = exp(-1 / (fs * tau))
//   tau_Fast = 0.125 s, tau_Slow = 1.000 s
//
// Peak detector:
//   Computes sample-domain peak sound level LCpeak = 20*log10(max|p_C[n]| / p0)
//   and LZpeak = 20*log10(max|p_Z[n]| / p0).
//   NOTE (Metrology disclosure): Sample-domain peak at fs = 48 kHz does not
//   reconstruct intersample peaks between discrete samples (for high-frequency
//   narrow transients near Nyquist, true analog peak can exceed sample peak by
//   up to ~0.3-1.5 dB unless upsampled). Oversampled peak mode can be added if
//   CPU budget permits.
// ============================================================================
class TimeWeightingProcessor {
public:
    TimeWeightingProcessor();

    void init(double sample_rate_hz = static_cast<double>(kSampleRateHz));
    void reset();
    void reset_hold_extremes();
    void reset_peak_hold();

    // Process synchronized Z, A, C calibrated pressure blocks [Pa]
    // settling=true keeps exponential integrators running cleanly without polluting max/min holds
    void process_block(
        const double* p_z,
        const double* p_a,
        const double* p_c,
        size_t        count,
        bool          settling
    );

    // Hardware-FPU float32 hot-path overload (ESP32-S3 Xtensa LX7 fast path)
    void process_block_f32(
        const float* p_z,
        const float* p_a,
        const float* p_c,
        size_t       count,
        bool         settling
    );

    TimeWeightingSnapshot snapshot(double ref_laeq_1s_db = NAN, double ref_lceq_1s_db = NAN) const;

    // Instantaneous block-end values (for 100 ms statistical histogram updates)
    double current_laf_db() const;
    double current_las_db() const;
    double current_lc_peak_block_db() const;

private:
    double fs_hz_;
    double alpha_fast_;
    double alpha_slow_;
    double one_minus_fast_;
    double one_minus_slow_;

    // Exponentially-weighted mean-square pressure accumulators [Pa^2]
    double ms_af_;
    double ms_as_;
    double ms_cf_;
    double ms_cs_;
    double ms_zf_;
    double ms_zs_;

    // Hold extremes [Pa^2] or [Pa]
    double max_ms_af_;
    double min_ms_af_;
    double max_ms_as_;
    double min_ms_as_;
    double max_abs_pc_;       // Session / resettable LCpeak
    double max_abs_pz_;       // Session / resettable LZpeak
    double block_max_abs_pc_; // Last-block peak for impulsive crest factor
    double block_max_abs_pa_;

    bool   has_valid_sample_;
    bool   has_hold_sample_;
};

} // namespace suara

#endif // SUARA_TIME_WEIGHTING_H
