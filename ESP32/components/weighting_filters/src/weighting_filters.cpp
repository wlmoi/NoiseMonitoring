#include "weighting_filters.h"
#include <cstring>

namespace suara {

WeightingFilterBank::WeightingFilterBank()
    : fs_hz_(static_cast<double>(kSampleRateHz)),
      pa_per_norm_unit_(math::compute_pa_per_norm_unit(kInmp441NominalSensDbfs, kInmp441NominalRefSpl)),
      comp_enabled_(false),
      samples_since_reset_(0),
      settling_samples_(kSampleRateHz) // 1.0 s default settling guard
{
    init(fs_hz_);
}

void WeightingFilterBank::init(double sample_rate_hz) {
    fs_hz_ = sample_rate_hz;
    settling_samples_ = static_cast<uint64_t>(fs_hz_ * 1.0);
    dc_blocker_.configure(coeffs::kDcBlockerSos, coeffs::kDcBlockerSosCount);
    a_filter_.configure(coeffs::kAWeightingSos, coeffs::kAWeightingSosCount);
    c_filter_.configure(coeffs::kCWeightingSos, coeffs::kCWeightingSosCount);
    comp_filter_.configure(nullptr, 0);
    comp_enabled_ = false;
    samples_since_reset_ = 0;
}

void WeightingFilterBank::reset() {
    dc_blocker_.reset();
    comp_filter_.reset();
    a_filter_.reset();
    c_filter_.reset();
    samples_since_reset_ = 0;
}

void WeightingFilterBank::set_settling_duration_s(double seconds) {
    if (seconds < 0.0) {
        seconds = 0.0;
    }
    settling_samples_ = static_cast<uint64_t>(fs_hz_ * seconds);
}

bool WeightingFilterBank::apply_calibration(const CalibrationProfile& profile) {
    if (!std::isfinite(profile.pa_per_norm_unit) || profile.pa_per_norm_unit <= 0.0) {
        return false;
    }
    pa_per_norm_unit_ = profile.pa_per_norm_unit;

    if (profile.comp_enabled && profile.comp_sos_count > 0 &&
        profile.comp_sos_count <= kMaxCompSosSections) {
        math::BiquadCascade candidate;
        if (!candidate.configure(profile.comp_sos, profile.comp_sos_count)) {
            return false;
        }
        // Strict stability guard: never activate an unstable compensation filter
        if (!candidate.is_stable(0.995)) {
            return false;
        }
        comp_filter_.configure(profile.comp_sos, profile.comp_sos_count);
        comp_enabled_ = true;
    } else {
        comp_filter_.configure(nullptr, 0);
        comp_enabled_ = false;
    }

    // Reset filter states cleanly when calibration filter changes to avoid step transient
    reset();
    return true;
}

void WeightingFilterBank::process_pcm24_block(
    const int32_t* pcm24_in,
    size_t         count,
    double*        p_z_out,
    double*        p_a_out,
    double*        p_c_out,
    double*        raw_norm_out,
    uint64_t*      clipped_count_out,
    double*        dc_mean_norm_out
) {
    if (!pcm24_in || count == 0) {
        return;
    }

    uint64_t clips = 0;
    double dc_sum = 0.0;

    for (size_t i = 0; i < count; ++i) {
        int32_t s24 = pcm24_in[i];
        if (math::is_pcm24_clipped(s24)) {
            ++clips;
        }
        double x_norm = math::pcm24_to_norm(s24);
        dc_sum += x_norm;
        if (raw_norm_out) {
            raw_norm_out[i] = x_norm;
        }

        // 1. Continuous stateful DC blocker
        double x_dc = dc_blocker_.process_sample(x_norm);

        // 2. Single sensitivity gain (Pa/unit) — NEVER applied twice!
        double p_cal = x_dc * pa_per_norm_unit_;

        // 3. Optional bounded SOS frequency-response compensation (Mode C)
        if (comp_enabled_) {
            p_cal = comp_filter_.process_sample(p_cal);
        }

        // 4. Independent broadband Z, A, and C outputs
        if (p_z_out) {
            p_z_out[i] = p_cal;
        }
        if (p_a_out) {
            p_a_out[i] = a_filter_.process_sample(p_cal);
        }
        if (p_c_out) {
            p_c_out[i] = c_filter_.process_sample(p_cal);
        }
    }

    samples_since_reset_ += count;
    if (clipped_count_out) {
        *clipped_count_out = clips;
    }
    if (dc_mean_norm_out) {
        *dc_mean_norm_out = dc_sum / static_cast<double>(count);
    }
}

void WeightingFilterBank::process_pcm24_block_f32(
    const int32_t* pcm24_in,
    size_t         count,
    float*         p_z_out,
    float*         p_a_out,
    float*         p_c_out,
    float*         raw_norm_out,
    uint64_t*      clipped_count_out,
    double*        dc_mean_norm_out
) {
    if (!pcm24_in || count == 0 || !p_z_out) {
        return;
    }

    uint64_t clips = 0;
    float dc_sum = 0.0f;
    static constexpr float kInvFullScale = 1.0f / static_cast<float>(kPcm24FullScalePeak);
    const double gain_d = pa_per_norm_unit_;

    // 1. PCM24 normalize + continuous double-precision 3 Hz DC blocker (1 SOS section) + single gain
    for (size_t i = 0; i < count; ++i) {
        int32_t s24 = pcm24_in[i];
        if (math::is_pcm24_clipped(s24)) {
            ++clips;
        }
        float x_norm_f = static_cast<float>(s24) * kInvFullScale;
        dc_sum += x_norm_f;
        if (raw_norm_out) {
            raw_norm_out[i] = x_norm_f;
        }

        double x_dc = dc_blocker_.process_sample(static_cast<double>(x_norm_f));
        p_z_out[i] = static_cast<float>(x_dc * gain_d);
    }

    // 2. Optional bounded SOS frequency-response compensation (Mode C) via ESP-DSP float32
    if (comp_enabled_) {
        comp_filter_.process_block_f32(p_z_out, p_z_out, count);
    }

    // 3. Independent broadband A and C weighting filters via ESP-DSP dsps_biquad_f32
    if (p_a_out) {
        a_filter_.process_block_f32(p_z_out, p_a_out, count);
    }
    if (p_c_out) {
        c_filter_.process_block_f32(p_z_out, p_c_out, count);
    }

    samples_since_reset_ += count;
    if (clipped_count_out) {
        *clipped_count_out = clips;
    }
    if (dc_mean_norm_out) {
        *dc_mean_norm_out = static_cast<double>(dc_sum) / static_cast<double>(count);
    }
}

void WeightingFilterBank::process_pressure_block(
    const double* p_in,
    size_t        count,
    double*       p_z_out,
    double*       p_a_out,
    double*       p_c_out
) {
    if (!p_in || count == 0) {
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        double p = p_in[i];
        if (p_z_out) {
            p_z_out[i] = p;
        }
        if (p_a_out) {
            p_a_out[i] = a_filter_.process_sample(p);
        }
        if (p_c_out) {
            p_c_out[i] = c_filter_.process_sample(p);
        }
    }
    samples_since_reset_ += count;
}

double WeightingFilterBank::digital_weighting_db(
    WeightingType w,
    double f_hz,
    bool include_dc_blocker
) const {
    double resp = include_dc_blocker ? dc_blocker_.magnitude_db(f_hz, fs_hz_) : 0.0;
    if (w == WeightingType::A) {
        resp += a_filter_.magnitude_db(f_hz, fs_hz_);
    } else if (w == WeightingType::C) {
        resp += c_filter_.magnitude_db(f_hz, fs_hz_);
    }
    return resp;
}

double WeightingFilterBank::compensation_response_db(double f_hz) const {
    if (!comp_enabled_) {
        return 0.0;
    }
    return comp_filter_.magnitude_db(f_hz, fs_hz_);
}

double WeightingFilterBank::total_cascade_db(WeightingType w, double f_hz) const {
    return digital_weighting_db(w, f_hz, true) + compensation_response_db(f_hz);
}

} // namespace suara
