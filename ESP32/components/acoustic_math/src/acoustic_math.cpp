#include "acoustic_math.h"
#include <algorithm>
#include <cstring>

#ifdef ESP_PLATFORM
#include "dsps_biquad.h"
#endif

namespace suara {
namespace math {

double compute_pa_per_norm_unit(double sensitivity_dbfs_at_ref, double reference_spl_db) {
    double p_ref_rms = kReferencePressurePa * std::pow(10.0, reference_spl_db / 20.0);
    double x_norm_rms = std::pow(10.0, sensitivity_dbfs_at_ref / 20.0) * kInvSqrt2;
    return p_ref_rms / x_norm_rms;
}

double norm_rms_to_dbfs_aes17(double rms_norm) {
    if (!std::isfinite(rms_norm) || rms_norm <= 1.0e-15) {
        return NAN;
    }
    return 20.0 * std::log10(rms_norm * kSqrt2);
}

double norm_peak_to_dbfs(double peak_norm) {
    if (!std::isfinite(peak_norm) || peak_norm <= 1.0e-15) {
        return NAN;
    }
    return 20.0 * std::log10(peak_norm);
}

double mean_square_pa_to_db_spl(double mean_square_pa2) {
    if (!std::isfinite(mean_square_pa2) || mean_square_pa2 <= kMinEnergyPa2) {
        return NAN;
    }
    return 10.0 * std::log10(mean_square_pa2 / kReferencePressureSq);
}

double rms_pa_to_db_spl(double rms_pa) {
    if (!std::isfinite(rms_pa) || rms_pa <= 1.0e-15) {
        return NAN;
    }
    return 20.0 * std::log10(rms_pa / kReferencePressurePa);
}

double peak_pa_to_db_spl(double peak_pa) {
    return rms_pa_to_db_spl(peak_pa);
}

double exposure_pa2s_to_db(double energy_pa2_s) {
    if (!std::isfinite(energy_pa2_s) || energy_pa2_s <= kMinEnergyPa2) {
        return NAN;
    }
    return 10.0 * std::log10(energy_pa2_s / kReferencePressureSq);
}

double energy_sum_db(const double* levels_db, size_t count) {
    if (!levels_db || count == 0) {
        return NAN;
    }
    double sum_lin = 0.0;
    size_t valid = 0;
    for (size_t i = 0; i < count; ++i) {
        if (std::isfinite(levels_db[i])) {
            sum_lin += std::pow(10.0, levels_db[i] / 10.0);
            ++valid;
        }
    }
    if (valid == 0 || sum_lin <= 1.0e-30) {
        return NAN;
    }
    return 10.0 * std::log10(sum_lin);
}

// ============================================================================
// BiquadCascade
// ============================================================================
BiquadCascade::BiquadCascade() : count_(0) {
    std::memset(coeffs_, 0, sizeof(coeffs_));
    std::memset(states_, 0, sizeof(states_));
    std::memset(coeffs_f32_, 0, sizeof(coeffs_f32_));
    std::memset(states_f32_, 0, sizeof(states_f32_));
}

bool BiquadCascade::configure(const BiquadCoeffs* sections, size_t count) {
    if (count > kMaxSections) {
        return false;
    }
    if (count > 0 && sections == nullptr) {
        return false;
    }
    count_ = count;
    for (size_t i = 0; i < count; ++i) {
        coeffs_[i] = sections[i];
        coeffs_f32_[i][0] = static_cast<float>(sections[i].b0);
        coeffs_f32_[i][1] = static_cast<float>(sections[i].b1);
        coeffs_f32_[i][2] = static_cast<float>(sections[i].b2);
        coeffs_f32_[i][3] = static_cast<float>(sections[i].a1);
        coeffs_f32_[i][4] = static_cast<float>(sections[i].a2);
    }
    reset();
    return true;
}

void BiquadCascade::reset() {
    std::memset(states_, 0, sizeof(states_));
    std::memset(states_f32_, 0, sizeof(states_f32_));
}

void BiquadCascade::process_block(const double* in, double* out, size_t n) {
    if (!in || !out || n == 0) {
        return;
    }
    if (count_ == 0) {
        if (in != out) {
            std::memcpy(out, in, n * sizeof(double));
        }
        return;
    }
    for (size_t k = 0; k < n; ++k) {
        out[k] = process_sample(in[k]);
    }
}

void BiquadCascade::process_block_f32(const float* in, float* out, size_t n) {
    if (!in || !out || n == 0) {
        return;
    }
    if (count_ == 0) {
        if (in != out) {
            std::memcpy(out, in, n * sizeof(float));
        }
        return;
    }

    const float* src = in;
    for (size_t s = 0; s < count_; ++s) {
#ifdef ESP_PLATFORM
        dsps_biquad_f32(src, out, static_cast<int>(n), coeffs_f32_[s], states_f32_[s]);
#else
        // Exact Direct Form II float32 fallback matching dsps_biquad_f32_ansi bit-for-bit
        const float b0 = coeffs_f32_[s][0];
        const float b1 = coeffs_f32_[s][1];
        const float b2 = coeffs_f32_[s][2];
        const float a1 = coeffs_f32_[s][3];
        const float a2 = coeffs_f32_[s][4];
        float w0 = states_f32_[s][0];
        float w1 = states_f32_[s][1];
        for (size_t i = 0; i < n; ++i) {
            float d0 = src[i] - a1 * w0 - a2 * w1;
            out[i] = b0 * d0 + b1 * w0 + b2 * w1;
            w1 = w0;
            w0 = d0;
        }
        states_f32_[s][0] = w0;
        states_f32_[s][1] = w1;
#endif
        src = out; // Subsequent sections process in-place
    }
}

double biquad_pole_radius(const BiquadCoeffs& c) {
    // Roots of z^2 + a1*z + a2 = 0
    double disc = c.a1 * c.a1 - 4.0 * c.a2;
    if (disc >= 0.0) {
        double sd = std::sqrt(disc);
        double r1 = std::fabs(0.5 * (-c.a1 + sd));
        double r2 = std::fabs(0.5 * (-c.a1 - sd));
        return std::max(r1, r2);
    }
    // Complex conjugate pair: |z|^2 = a2
    return std::sqrt(std::max(0.0, c.a2));
}

double biquad_magnitude_sq(const BiquadCoeffs& c, double w_rad) {
    double cw = std::cos(w_rad);
    double sw = std::sin(w_rad);
    double c2w = std::cos(2.0 * w_rad);
    double s2w = std::sin(2.0 * w_rad);

    double num_re = c.b0 + c.b1 * cw + c.b2 * c2w;
    double num_im = -(c.b1 * sw + c.b2 * s2w);
    double den_re = 1.0 + c.a1 * cw + c.a2 * c2w;
    double den_im = -(c.a1 * sw + c.a2 * s2w);

    double num_sq = num_re * num_re + num_im * num_im;
    double den_sq = den_re * den_re + den_im * den_im;
    if (den_sq <= 1.0e-30) {
        return 0.0;
    }
    return num_sq / den_sq;
}

double BiquadCascade::magnitude_db(double f_hz, double fs_hz) const {
    if (fs_hz <= 0.0 || f_hz < 0.0) {
        return NAN;
    }
    double w = 2.0 * kPi * f_hz / fs_hz;
    double mag_sq = 1.0;
    for (size_t i = 0; i < count_; ++i) {
        mag_sq *= biquad_magnitude_sq(coeffs_[i], w);
    }
    if (mag_sq <= 1.0e-30) {
        return -300.0;
    }
    return 10.0 * std::log10(mag_sq);
}

double BiquadCascade::max_pole_radius() const {
    double rmax = 0.0;
    for (size_t i = 0; i < count_; ++i) {
        rmax = std::max(rmax, biquad_pole_radius(coeffs_[i]));
    }
    return rmax;
}

bool BiquadCascade::is_stable(double max_allowed_radius) const {
    return max_pole_radius() < max_allowed_radius;
}

// ============================================================================
// IEC 61672-1 Analytical Reference Formulas
// ============================================================================
double iec61672_c_weighting_db(double f_hz) {
    if (f_hz <= 0.0) {
        return NAN;
    }
    static constexpr double f1 = 20.598997;
    static constexpr double f4 = 12194.217;
    double f2 = f_hz * f_hz;
    double num = (f4 * f4) * f2;
    double den = (f2 + f1 * f1) * (f2 + f4 * f4);
    double cf = 20.0 * std::log10(num / den);

    static constexpr double f1k2 = 1000.0 * 1000.0;
    double c1k = 20.0 * std::log10(((f4 * f4) * f1k2) / ((f1k2 + f1 * f1) * (f1k2 + f4 * f4)));
    return cf - c1k;
}

double iec61672_a_weighting_db(double f_hz) {
    if (f_hz <= 0.0) {
        return NAN;
    }
    static constexpr double f1 = 20.598997;
    static constexpr double f2 = 107.65265;
    static constexpr double f3 = 737.86223;
    static constexpr double f4 = 12194.217;
    double fr2 = f_hz * f_hz;
    double num = (f4 * f4) * (fr2 * fr2);
    double den = (fr2 + f1 * f1) * std::sqrt((fr2 + f2 * f2) * (fr2 + f3 * f3)) * (fr2 + f4 * f4);
    double af = 20.0 * std::log10(num / den);

    static constexpr double f1k2 = 1000.0 * 1000.0;
    double a1k = 20.0 * std::log10(
        ((f4 * f4) * (f1k2 * f1k2)) /
        ((f1k2 + f1 * f1) * std::sqrt((f1k2 + f2 * f2) * (f1k2 + f3 * f3)) * (f1k2 + f4 * f4))
    );
    return af - a1k;
}

BiquadCoeffs design_peaking_eq_biquad(double f0_hz, double gain_db, double q, double fs_hz) {
    // Unity bypass when gain is negligible (avoids pointless pole-zero cancellation near z=1)
    if (std::fabs(gain_db) < 1.0e-4) {
        return {1.0, 0.0, 0.0, 0.0, 0.0};
    }

    // Audio EQ Cookbook peaking filter (exact bilinear transform of analog peaking EQ)
    double clamped_f0 = std::max(10.0, std::min(f0_hz, fs_hz * 0.48));
    double clamped_q = std::max(0.2, std::min(q, 12.0));
    double clamped_g = std::max(-12.0, std::min(gain_db, 12.0));

    double A = std::pow(10.0, clamped_g / 40.0);
    double w0 = 2.0 * kPi * clamped_f0 / fs_hz;
    double cos_w0 = std::cos(w0);
    double alpha = std::sin(w0) / (2.0 * clamped_q);

    double b0 = 1.0 + alpha * A;
    double b1 = -2.0 * cos_w0;
    double b2 = 1.0 - alpha * A;
    double a0 = 1.0 + alpha / A;
    double a1 = -2.0 * cos_w0;
    double a2 = 1.0 - alpha / A;

    BiquadCoeffs c;
    c.b0 = b0 / a0;
    c.b1 = b1 / a0;
    c.b2 = b2 / a0;
    c.a1 = a1 / a0;
    c.a2 = a2 / a0;
    return c;
}

// ============================================================================
// CRC32 (IEEE 802.3 polynomial 0xEDB88320)
// ============================================================================
uint32_t crc32_compute(const void* data, size_t len, uint32_t init) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    uint32_t crc = ~init;
    for (size_t i = 0; i < len; ++i) {
        crc ^= bytes[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

uint32_t calibration_profile_crc32(const CalibrationProfile& profile) {
    return crc32_compute(&profile, offsetof(CalibrationProfile, crc32));
}

} // namespace math
} // namespace suara
