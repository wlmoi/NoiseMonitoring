#ifndef SUARA_WEIGHTING_FILTERS_H
#define SUARA_WEIGHTING_FILTERS_H

#include "suara_common_types.h"
#include "acoustic_math.h"
#include "weighting_coeffs.h"

namespace suara {

// ============================================================================
// Independent Broadband Signal Conditioning & A / C / Z Weighting Bank
// ============================================================================
// Signal path (STRICTLY applied ONCE — zero duplicate gain!):
//   PCM24 -> norm [-1, +1) -> Continuous Stateful DC Blocker (3 Hz 2nd-ord HPF)
//         -> Single Sensitivity Gain (pa_per_norm_unit)
//         -> Optional Bounded SOS Frequency-Response Compensation (Mode C only)
//         => Calibrated broadband Z-weighted pressure p_Z(t) [Pa]
//            +--> Independent broadband A-weighting SOS cascade -> p_A(t) [Pa]
//            +--> Independent broadband C-weighting SOS cascade -> p_C(t) [Pa]
//
// NEVER computes LAeq/LZeq/LCeq by summing 1/3-octave bands!
// ============================================================================
class WeightingFilterBank {
public:
    WeightingFilterBank();

    void init(double sample_rate_hz = static_cast<double>(kSampleRateHz));
    void reset();

    // Configure single sensitivity gain + optional bounded SOS compensation from active CalibrationProfile
    bool apply_calibration(const CalibrationProfile& profile);

    // Process one block of signed 24-bit PCM samples into continuous Z, A, and C pressure buffers [Pa]
    // Also returns raw normalized block (before calibration) if raw_norm_out != nullptr,
    // plus clip count and DC offset estimate for diagnostics.
    void process_pcm24_block(
        const int32_t* pcm24_in,
        size_t         count,
        double*        p_z_out,
        double*        p_a_out,
        double*        p_c_out,
        double*        raw_norm_out,
        uint64_t*      clipped_count_out,
        double*        dc_mean_norm_out
    );

    // Hardware-FPU / ESP-DSP accelerated float32 streaming path (keeps 3 Hz DC blocker in double
    // for zero low-frequency pole-quantization drift; runs A/C/comp via dsps_biquad_f32!).
    void process_pcm24_block_f32(
        const int32_t* pcm24_in,
        size_t         count,
        float*         p_z_out,
        float*         p_a_out,
        float*         p_c_out,
        float*         raw_norm_out,
        uint64_t*      clipped_count_out,
        double*        dc_mean_norm_out
    );

    // Process already-calibrated pressure [Pa] directly through Z (identity), A, and C filters
    // (useful for analytical verification and DIGITAL_SELF_TEST injection in Pascals)
    void process_pressure_block(
        const double* p_in,
        size_t        count,
        double*       p_z_out,
        double*       p_a_out,
        double*       p_c_out
    );

    // True while filter startup/reset transient is settling (default 1.0 s)
    bool is_settling() const { return samples_since_reset_ < settling_samples_; }
    uint64_t samples_since_reset() const { return samples_since_reset_; }
    void set_settling_duration_s(double seconds);

    // Analytical frequency response queries (separate digital weighting vs mic compensation vs cascade)
    double digital_weighting_db(WeightingType w, double f_hz, bool include_dc_blocker = true) const;
    double compensation_response_db(double f_hz) const;
    double total_cascade_db(WeightingType w, double f_hz) const;

    double pa_per_norm_unit() const { return pa_per_norm_unit_; }
    bool   compensation_enabled() const { return comp_enabled_; }

private:
    double              fs_hz_;
    double              pa_per_norm_unit_;
    bool                comp_enabled_;
    uint64_t            samples_since_reset_;
    uint64_t            settling_samples_;

    math::BiquadCascade dc_blocker_;
    math::BiquadCascade comp_filter_;
    math::BiquadCascade a_filter_;
    math::BiquadCascade c_filter_;
};

} // namespace suara

#endif // SUARA_WEIGHTING_FILTERS_H
