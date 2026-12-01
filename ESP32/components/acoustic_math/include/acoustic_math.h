#ifndef SUARA_ACOUSTIC_MATH_H
#define SUARA_ACOUSTIC_MATH_H

#include "suara_common_types.h"
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace suara {
namespace math {

static constexpr double kPi          = 3.14159265358979323846;
static constexpr double kSqrt2       = 1.41421356237309504880;
static constexpr double kInvSqrt2    = 0.70710678118654752440;
static constexpr double kMinEnergyPa2 = 1.0e-30;
static constexpr int32_t kPcm24MaxPos = 8388607;   // +2^23 - 1
static constexpr int32_t kPcm24MinNeg = -8388608;  // -2^23
static constexpr int32_t kPcm24ClipThresh = 8380219; // ~99.9% FS (-0.0087 dBFS)

// Extract signed 24-bit sample from 32-bit left-justified I2S slot (arithmetic shift right by 8)
inline int32_t extract_pcm24_from_i2s32(int32_t i2s_slot32) {
    // Arithmetic shift right by 8 preserves sign for 24-bit MSB-aligned I2S data
    return (i2s_slot32 >> 8);
}

// Sign-extend raw 24-bit two's-complement value in lower 24 bits to int32_t
inline int32_t sign_extend_pcm24(uint32_t raw24) {
    uint32_t masked = raw24 & 0x00FFFFFFu;
    if (masked & 0x00800000u) {
        return static_cast<int32_t>(masked | 0xFF000000u);
    }
    return static_cast<int32_t>(masked);
}

// Normalize signed 24-bit PCM to [-1.0, +1.0) using FS_peak = 2^23
inline double pcm24_to_norm(int32_t pcm24) {
    return static_cast<double>(pcm24) / kPcm24FullScalePeak;
}

inline bool is_pcm24_clipped(int32_t pcm24) {
    return (pcm24 >= kPcm24ClipThresh) || (pcm24 <= -kPcm24ClipThresh);
}

// Compute Pa per normalized sample unit from AES17 sine-wave dBFS sensitivity at reference SPL:
//   p_ref_rms = p0 * 10^(ref_spl_db / 20)
//   x_norm_rms_at_ref = 10^(sens_dbfs / 20) / sqrt(2)
//   pa_per_norm_unit = p_ref_rms / x_norm_rms_at_ref
// Verification: a 1 kHz sine wave with peak amplitude 10^(-26/20)*2^23 (-26 dBFS AES17)
// has RMS(x_norm) = 10^(-26/20)/sqrt(2), so RMS(p) = p_ref_rms -> EXACT 94.000000 dB SPL!
double compute_pa_per_norm_unit(double sensitivity_dbfs_at_ref, double reference_spl_db);

// AES17 sine-wave RMS dBFS: 0 dBFS = full-scale sine wave (RMS = 2^23 / sqrt(2))
double norm_rms_to_dbfs_aes17(double rms_norm);

// Peak sample dBFS: 0 dBFS = full-scale peak (2^23)
double norm_peak_to_dbfs(double peak_norm);

// Safe dB SPL from mean-square pressure (Pa^2). Returns NAN if invalid or <= 0.
double mean_square_pa_to_db_spl(double mean_square_pa2);

// Safe dB SPL from RMS pressure (Pa). Returns NAN if invalid or <= 0.
double rms_pa_to_db_spl(double rms_pa);

// Safe dB SPL from peak pressure (Pa). Returns NAN if invalid or <= 0.
double peak_pa_to_db_spl(double peak_pa);

// Safe Sound Exposure Level (LAE = 10*log10(E / (p0^2 * 1s))) from integrated Pa^2*s
double exposure_pa2s_to_db(double energy_pa2_s);

// Energy-domain log sum of dB values (ignores NAN entries; returns NAN if none valid)
double energy_sum_db(const double* levels_db, size_t count);

// Direct Form II Transposed Biquad SOS Cascade (double-precision state for metrology accuracy;
// optionally dispatches float blocks via ESP-DSP on ESP_PLATFORM when explicitly requested).
class BiquadCascade {
public:
    static constexpr size_t kMaxSections = 10;

    BiquadCascade();

    bool configure(const BiquadCoeffs* sections, size_t count);
    void reset();

    size_t section_count() const { return count_; }
    const BiquadCoeffs* sections() const { return coeffs_; }

    // Single-sample stateful processing (double precision, zero heap allocation)
    inline double process_sample(double x) {
        double y = x;
        for (size_t i = 0; i < count_; ++i) {
            const BiquadCoeffs& c = coeffs_[i];
            BiquadState& s = states_[i];
            double out = c.b0 * y + s.z1;
            s.z1 = c.b1 * y - c.a1 * out + s.z2;
            s.z2 = c.b2 * y - c.a2 * out;
            y = out;
        }
        return y;
    }

    // Block stateful processing (in-place allowed when in == out)
    void process_block(const double* in, double* out, size_t n);
    void process_block_f32(const float* in, float* out, size_t n);

    // Analytical magnitude response in dB at frequency f_hz (sample rate fs_hz)
    double magnitude_db(double f_hz, double fs_hz) const;

    // Maximum pole radius across all sections (< 1.0 required for BIBO stability)
    double max_pole_radius() const;
    bool is_stable(double max_allowed_radius = 0.9999) const;

private:
    size_t       count_;
    BiquadCoeffs coeffs_[kMaxSections];
    BiquadState  states_[kMaxSections];
    // 32-bit float mirror in exact ESP-DSP dsps_biquad_f32 layout:
    //   coeffs_f32_[s] = {b0, b1, b2, a1, a2}, states_f32_[s] = {w0, w1} (Direct Form II)
    float        coeffs_f32_[kMaxSections][5];
    float        states_f32_[kMaxSections][2];
};

// Analytical IEC 61672-1 exact weighting formulas (reference / verification)
double iec61672_a_weighting_db(double f_hz);
double iec61672_c_weighting_db(double f_hz);

// Design RBJ Audio EQ Cookbook peaking EQ biquad (used by filter_optimizer)
BiquadCoeffs design_peaking_eq_biquad(double f0_hz, double gain_db, double q, double fs_hz);

// Pole radius of a single biquad section
double biquad_pole_radius(const BiquadCoeffs& c);

// Magnitude squared of a single biquad section at normalized radian frequency w = 2*pi*f/fs
double biquad_magnitude_sq(const BiquadCoeffs& c, double w_rad);

// Standard IEEE 802.3 CRC32 (for CalibrationProfile & DataLogger integrity)
uint32_t crc32_compute(const void* data, size_t len, uint32_t init = 0u);

// CalibrationProfile CRC helper (computes CRC over all fields preceding crc32)
uint32_t calibration_profile_crc32(const CalibrationProfile& profile);

} // namespace math
} // namespace suara

#endif // SUARA_ACOUSTIC_MATH_H
