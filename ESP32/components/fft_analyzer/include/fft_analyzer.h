#ifndef SUARA_FFT_ANALYZER_H
#define SUARA_FFT_ANALYZER_H

#include "suara_common_types.h"
#include "acoustic_math.h"

namespace suara {

// ============================================================================
// Precision Narrowband FFT Spectrum & Shared Acoustic Feature Analyzer
// ============================================================================
// - Default 4096-pt at 48 kHz (df = 11.71875 Hz), configurable 1024/2048/4096/8192
// - Periodic Hann window with exact Coherent Gain (0.5) & ENBW (1.5 bins)
// - Outputs:
//     * dBFS (AES17 sine-wave convention, 0 dBFS = full-scale sine)
//     * Calibrated single-sided RMS amplitude spectrum (dB SPL)
//     * One-sided Power Spectral Density (dB re (20 uPa)^2 / Hz)
//     * Parabolic-interpolated peaks, fundamental & harmonics, THD%
//     * Shared spectral feature vector for edge-ai (centroid, bandwidth,
//       rolloff 85%, Wiener flatness, flux, Shannon entropy, harmonic ratio, ZCR)
// - ESP-IDF: uses ESP-DSP dsps_fft2r_fc32 when ESP_PLATFORM is defined;
//   native host: pure C++17 radix-2 Cooley-Tukey FFT fallback.
// - Zero heap allocations in hot path!
// ============================================================================
struct SpectralDescriptors {
    float   centroid_hz;
    float   bandwidth_hz;
    float   rolloff_85_hz;
    float   flatness;
    float   flux;
    float   entropy;
    float   harmonic_ratio;
    float   zero_crossing_rate_hz;
    float   dominant_freq_hz;
    float   tonal_prominence_db;
    uint8_t harmonic_count;
    bool    valid;
};

class FftAnalyzer {
public:
    FftAnalyzer();

    bool init(uint16_t fft_size = static_cast<uint16_t>(kDefaultFftSize),
              double   sample_rate_hz = static_cast<double>(kSampleRateHz));
    void reset();
    void reset_peak_hold();

    // Feed calibrated pressure p_z [Pa] AND raw normalized samples (for accurate dBFS output).
    // Returns true whenever a new FFT frame has been computed (50% overlap).
    bool push_block(const double* p_z, const double* raw_norm, size_t count, double pa_per_norm_unit);
    bool push_block_f32(const float* p_z, const float* raw_norm, size_t count, double pa_per_norm_unit);

    // Direct one-shot computation on an exact fft_size pressure buffer (useful for unit tests / calibration)
    bool compute_frame(const double* p_z, const double* raw_norm, double pa_per_norm_unit);

    const FftSnapshot&         snapshot() const { return snapshot_; }
    const SpectralDescriptors& descriptors() const { return descriptors_; }

    uint16_t fft_size() const { return fft_size_; }
    uint16_t bin_count() const { return bin_count_; }

    // Read-only pointers to bin arrays (length = bin_count() = fft_size/2 + 1)
    const float* mag_db_spl() const { return mag_db_spl_; }
    const float* mag_dbfs() const { return mag_dbfs_; }
    const float* psd_db_spl_hz() const { return psd_db_spl_hz_; }
    const float* peak_hold_db_spl() const { return peak_hold_db_spl_; }

    double bin_to_freq_hz(size_t bin) const {
        return static_cast<double>(bin) * (fs_hz_ / static_cast<double>(fft_size_));
    }

private:
    void build_hann_window();
    void run_fft_inplace(float* interleaved_re_im, size_t n);
    void analyze_spectrum(double pa_per_norm_unit);

    uint16_t fft_size_;
    uint16_t bin_count_;
    uint16_t hop_size_;
    double   fs_hz_;
    double   coherent_gain_;
    double   s2_power_sum_;
    double   enbw_bins_;
    double   enbw_hz_;

    // Preallocated ring/working buffers (no heap allocation in process path)
    float    window_[kMaxFftSize];
    float    ring_pz_[kMaxFftSize];
    float    ring_raw_[kMaxFftSize];
    size_t   ring_write_;
    size_t   samples_since_hop_;
    size_t   total_filled_;

    // Complex interleaved FFT buffer [re0, im0, re1, im1, ...]
    float    fft_buf_[2 * kMaxFftSize];

    // Output spectra (bin_count_ <= kMaxFftSize/2 + 1 = 4097)
    static constexpr size_t kMaxBins = (kMaxFftSize / 2) + 1;
    float    mag_db_spl_[kMaxBins];
    float    mag_dbfs_[kMaxBins];
    float    psd_db_spl_hz_[kMaxBins];
    float    peak_hold_db_spl_[kMaxBins];
    float    prev_mag_lin_[kMaxBins];
    bool     has_prev_frame_;

    FftSnapshot         snapshot_;
    SpectralDescriptors descriptors_;
};

} // namespace suara

#endif // SUARA_FFT_ANALYZER_H
