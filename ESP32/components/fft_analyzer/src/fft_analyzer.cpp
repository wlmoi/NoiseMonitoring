#include "fft_analyzer.h"
#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef ESP_PLATFORM
#include "dsps_fft2r.h"
#endif

namespace suara {

namespace {
bool is_supported_fft_size(uint16_t n) {
    return (n == 1024 || n == 2048 || n == 4096 || n == 8192);
}
} // namespace

FftAnalyzer::FftAnalyzer()
    : fft_size_(static_cast<uint16_t>(kDefaultFftSize)),
      bin_count_(static_cast<uint16_t>(kDefaultFftSize / 2 + 1)),
      hop_size_(static_cast<uint16_t>(kDefaultFftSize / 2)),
      fs_hz_(static_cast<double>(kSampleRateHz)),
      coherent_gain_(0.5),
      s2_power_sum_(0.0),
      enbw_bins_(1.5),
      enbw_hz_(0.0),
      ring_write_(0),
      samples_since_hop_(0),
      total_filled_(0),
      has_prev_frame_(false)
{
    std::memset(window_, 0, sizeof(window_));
    std::memset(ring_pz_, 0, sizeof(ring_pz_));
    std::memset(ring_raw_, 0, sizeof(ring_raw_));
    std::memset(fft_buf_, 0, sizeof(fft_buf_));
    std::memset(prev_mag_lin_, 0, sizeof(prev_mag_lin_));
    init(fft_size_, fs_hz_);
}

bool FftAnalyzer::init(uint16_t fft_size, double sample_rate_hz) {
    if (!is_supported_fft_size(fft_size) || sample_rate_hz <= 0.0) {
        return false;
    }
    fft_size_ = fft_size;
    bin_count_ = static_cast<uint16_t>(fft_size / 2 + 1);
    hop_size_ = static_cast<uint16_t>(fft_size / 2); // 50% overlap
    fs_hz_ = sample_rate_hz;

#ifdef ESP_PLATFORM
    dsps_fft2r_init_fc32(nullptr, fft_size_);
#endif

    build_hann_window();
    reset();
    return true;
}

void FftAnalyzer::build_hann_window() {
    double sum_w = 0.0;
    double sum_w2 = 0.0;
    const double inv_n = 1.0 / static_cast<double>(fft_size_);
    for (size_t n = 0; n < fft_size_; ++n) {
        // Periodic Hann window (exact coherent gain = 0.5, ENBW = 1.5 bins)
        double w = 0.5 * (1.0 - std::cos(2.0 * math::kPi * static_cast<double>(n) * inv_n));
        window_[n] = static_cast<float>(w);
        sum_w += w;
        sum_w2 += w * w;
    }
    coherent_gain_ = sum_w * inv_n;
    s2_power_sum_ = sum_w2;
    enbw_bins_ = static_cast<double>(fft_size_) * sum_w2 / (sum_w * sum_w);
    enbw_hz_ = enbw_bins_ * (fs_hz_ / static_cast<double>(fft_size_));
}

void FftAnalyzer::reset() {
    std::memset(ring_pz_, 0, sizeof(ring_pz_));
    std::memset(ring_raw_, 0, sizeof(ring_raw_));
    std::memset(prev_mag_lin_, 0, sizeof(prev_mag_lin_));
    ring_write_ = 0;
    samples_since_hop_ = 0;
    total_filled_ = 0;
    has_prev_frame_ = false;

    for (size_t i = 0; i < kMaxBins; ++i) {
        mag_db_spl_[i] = NAN;
        mag_dbfs_[i] = NAN;
        psd_db_spl_hz_[i] = NAN;
        peak_hold_db_spl_[i] = NAN;
    }

    std::memset(&snapshot_, 0, sizeof(snapshot_));
    snapshot_.fft_size = fft_size_;
    snapshot_.bin_count = bin_count_;
    snapshot_.bin_width_hz = fs_hz_ / static_cast<double>(fft_size_);
    snapshot_.coherent_gain = coherent_gain_;
    snapshot_.enbw_bins = enbw_bins_;
    snapshot_.enbw_hz = enbw_hz_;
    snapshot_.fundamental_hz = NAN;
    snapshot_.thd_percent = NAN;
    snapshot_.valid = false;

    std::memset(&descriptors_, 0, sizeof(descriptors_));
    descriptors_.valid = false;
}

void FftAnalyzer::reset_peak_hold() {
    for (size_t i = 0; i < bin_count_; ++i) {
        peak_hold_db_spl_[i] = NAN;
    }
}

void FftAnalyzer::run_fft_inplace(float* data, size_t n) {
#ifdef ESP_PLATFORM
    dsps_fft2r_fc32(data, static_cast<int>(n));
    dsps_bit_rev_fc32(data, static_cast<int>(n));
#else
    // Pure C++17 iterative radix-2 Cooley-Tukey FFT (matches ESP-DSP unscaled forward DFT)
    // Bit-reversal permutation
    size_t j = 0;
    for (size_t i = 0; i < n; ++i) {
        if (i < j) {
            std::swap(data[2 * i], data[2 * j]);
            std::swap(data[2 * i + 1], data[2 * j + 1]);
        }
        size_t m = n >> 1;
        while (m >= 1 && j >= m) {
            j -= m;
            m >>= 1;
        }
        j += m;
    }

    // Danielson-Lanczos butterflies
    for (size_t len = 2; len <= n; len <<= 1) {
        double ang = -2.0 * math::kPi / static_cast<double>(len);
        double wlen_re = std::cos(ang);
        double wlen_im = std::sin(ang);
        size_t half = len >> 1;

        for (size_t i = 0; i < n; i += len) {
            double w_re = 1.0;
            double w_im = 0.0;
            for (size_t k = 0; k < half; ++k) {
                size_t u_idx = 2 * (i + k);
                size_t v_idx = 2 * (i + k + half);

                double u_re = data[u_idx];
                double u_im = data[u_idx + 1];
                double v_re = data[v_idx] * w_re - data[v_idx + 1] * w_im;
                double v_im = data[v_idx] * w_im + data[v_idx + 1] * w_re;

                data[u_idx]     = static_cast<float>(u_re + v_re);
                data[u_idx + 1] = static_cast<float>(u_im + v_im);
                data[v_idx]     = static_cast<float>(u_re - v_re);
                data[v_idx + 1] = static_cast<float>(u_im - v_im);

                double next_re = w_re * wlen_re - w_im * wlen_im;
                w_im = w_re * wlen_im + w_im * wlen_re;
                w_re = next_re;
            }
        }
    }
#endif
}

bool FftAnalyzer::push_block(
    const double* p_z,
    const double* raw_norm,
    size_t        count,
    double        pa_per_norm_unit
) {
    if (!p_z || count == 0) {
        return false;
    }
    bool computed = false;
    for (size_t i = 0; i < count; ++i) {
        ring_pz_[ring_write_] = static_cast<float>(p_z[i]);
        ring_raw_[ring_write_] = raw_norm ? static_cast<float>(raw_norm[i])
                                          : static_cast<float>(p_z[i] / std::max(pa_per_norm_unit, 1e-12));
        ring_write_ = (ring_write_ + 1) % fft_size_;
        if (total_filled_ < fft_size_) {
            ++total_filled_;
        }
        ++samples_since_hop_;

        if (total_filled_ >= fft_size_ && samples_since_hop_ >= hop_size_) {
            // Unwrap circular ring into windowed complex buffer
            size_t zcr_crossings = 0;
            float prev_x = 0.0f;
            for (size_t k = 0; k < fft_size_; ++k) {
                size_t idx = (ring_write_ + k) % fft_size_;
                float x = ring_pz_[idx];
                if (k > 0 && ((prev_x >= 0.0f && x < 0.0f) || (prev_x < 0.0f && x >= 0.0f))) {
                    ++zcr_crossings;
                }
                prev_x = x;
                fft_buf_[2 * k] = x * window_[k];
                fft_buf_[2 * k + 1] = 0.0f;
            }
            descriptors_.zero_crossing_rate_hz =
                static_cast<float>(static_cast<double>(zcr_crossings) * fs_hz_ / static_cast<double>(fft_size_));

            run_fft_inplace(fft_buf_, fft_size_);
            analyze_spectrum(pa_per_norm_unit);
            samples_since_hop_ = 0;
            computed = true;
        }
    }
    return computed;
}

bool FftAnalyzer::push_block_f32(
    const float* p_z,
    const float* raw_norm,
    size_t       count,
    double       pa_per_norm_unit
) {
    if (!p_z || count == 0) {
        return false;
    }
    const float inv_pa = 1.0f / static_cast<float>(std::max(pa_per_norm_unit, 1e-12));
    bool computed = false;
    for (size_t i = 0; i < count; ++i) {
        ring_pz_[ring_write_] = p_z[i];
        ring_raw_[ring_write_] = raw_norm ? raw_norm[i] : (p_z[i] * inv_pa);
        ring_write_ = (ring_write_ + 1) % fft_size_;
        if (total_filled_ < fft_size_) {
            ++total_filled_;
        }
        ++samples_since_hop_;

        if (total_filled_ >= fft_size_ && samples_since_hop_ >= hop_size_) {
            size_t zcr_crossings = 0;
            float prev_x = 0.0f;
            for (size_t k = 0; k < fft_size_; ++k) {
                size_t idx = (ring_write_ + k) % fft_size_;
                float x = ring_pz_[idx];
                if (k > 0 && ((prev_x >= 0.0f && x < 0.0f) || (prev_x < 0.0f && x >= 0.0f))) {
                    ++zcr_crossings;
                }
                prev_x = x;
                fft_buf_[2 * k] = x * window_[k];
                fft_buf_[2 * k + 1] = 0.0f;
            }
            descriptors_.zero_crossing_rate_hz =
                static_cast<float>(static_cast<double>(zcr_crossings) * fs_hz_ / static_cast<double>(fft_size_));

            run_fft_inplace(fft_buf_, fft_size_);
            analyze_spectrum(pa_per_norm_unit);
            samples_since_hop_ = 0;
            computed = true;
        }
    }
    return computed;
}

bool FftAnalyzer::compute_frame(const double* p_z, const double* raw_norm, double pa_per_norm_unit) {
    if (!p_z) {
        return false;
    }
    (void)raw_norm;
    size_t zcr_crossings = 0;
    double prev_x = 0.0;
    for (size_t k = 0; k < fft_size_; ++k) {
        double x = p_z[k];
        if (k > 0 && ((prev_x >= 0.0 && x < 0.0) || (prev_x < 0.0 && x >= 0.0))) {
            ++zcr_crossings;
        }
        prev_x = x;
        fft_buf_[2 * k] = static_cast<float>(x * static_cast<double>(window_[k]));
        fft_buf_[2 * k + 1] = 0.0f;
    }
    descriptors_.zero_crossing_rate_hz =
        static_cast<float>(static_cast<double>(zcr_crossings) * fs_hz_ / static_cast<double>(fft_size_));

    run_fft_inplace(fft_buf_, fft_size_);
    analyze_spectrum(pa_per_norm_unit);
    return true;
}

void FftAnalyzer::analyze_spectrum(double pa_per_norm_unit) {
    // Hardware-FPU float32 spectral bin loop (eliminates ~40 ms soft-double spike on ESP32-S3!)
    const float n_f = static_cast<float>(fft_size_);
    const float df_f = static_cast<float>(fs_hz_) / n_f;
    const float sum_w_f = static_cast<float>(coherent_gain_) * n_f;
    const float inv_sum_w_f = 1.0f / sum_w_f;
    const float sqrt2_inv_sum_w_f = static_cast<float>(math::kSqrt2) * inv_sum_w_f;
    const float inv_fs_s2_f = 1.0f / static_cast<float>(fs_hz_ * s2_power_sum_);
    const float inv_p0_f = 1.0f / static_cast<float>(kReferencePressurePa);
    const float inv_p0_sq_f = 1.0f / static_cast<float>(kReferencePressureSq);
    const float inv_pa_norm_sqrt2_f = static_cast<float>(math::kSqrt2 / std::max(pa_per_norm_unit, 1e-12));

    float total_power_pa2 = 0.0f;
    float weighted_f_sum = 0.0f;
    float log_mag_sum = 0.0f;
    float lin_mag_sum = 0.0f;
    float flux_sum = 0.0f;
    size_t active_bins = 0;

    for (size_t k = 0; k < bin_count_; ++k) {
        float re = fft_buf_[2 * k];
        float im = fft_buf_[2 * k + 1];
        float mag2 = re * re + im * im;
        float mag = std::sqrt(mag2);

        bool edge = (k == 0 || k == static_cast<size_t>(bin_count_ - 1));
        float rms_pa = edge ? (mag * inv_sum_w_f) : (mag * sqrt2_inv_sum_w_f);
        float psd_pa2_hz = (edge ? 1.0f : 2.0f) * mag2 * inv_fs_s2_f;

        float spl_db = (rms_pa > 1.0e-15f) ? (20.0f * std::log10(rms_pa * inv_p0_f)) : NAN;
        float dbfs = (rms_pa > 1.0e-15f) ? (20.0f * std::log10(rms_pa * inv_pa_norm_sqrt2_f)) : NAN;
        float psd_db = (psd_pa2_hz > 1.0e-30f) ? (10.0f * std::log10(psd_pa2_hz * inv_p0_sq_f)) : NAN;

        mag_db_spl_[k] = spl_db;
        mag_dbfs_[k] = dbfs;
        psd_db_spl_hz_[k] = psd_db;

        if (std::isfinite(spl_db)) {
            if (!std::isfinite(peak_hold_db_spl_[k]) || spl_db > peak_hold_db_spl_[k]) {
                peak_hold_db_spl_[k] = spl_db;
            }
        }

        float f = static_cast<float>(k) * df_f;
        if (f >= 20.0f && f <= 20000.0f) {
            float p_bin = psd_pa2_hz * df_f;
            total_power_pa2 += p_bin;
            weighted_f_sum += f * p_bin;
            float m_safe = (rms_pa > 1.0e-12f) ? rms_pa : 1.0e-12f;
            log_mag_sum += std::log(m_safe);
            lin_mag_sum += m_safe;
            ++active_bins;

            if (has_prev_frame_) {
                float diff = rms_pa - prev_mag_lin_[k];
                if (diff > 0.0f) {
                    flux_sum += diff * diff;
                }
            }
        }
        prev_mag_lin_[k] = rms_pa;
    }
    has_prev_frame_ = true;

    const double df = static_cast<double>(df_f);

    // Spectral centroid, bandwidth, 85% rolloff, entropy, flatness, flux (float32 fast path)
    float centroid = 0.0f;
    float bandwidth_var = 0.0f;
    float rolloff85 = 0.0f;
    float entropy = 0.0f;
    if (total_power_pa2 > 1.0e-30f && active_bins > 0) {
        centroid = weighted_f_sum / total_power_pa2;
        float inv_tot_p = 1.0f / total_power_pa2;
        float cum_p = 0.0f;
        bool found_rolloff = false;
        float target_rolloff = 0.85f * total_power_pa2;
        float bin_scale = 2.0f * inv_fs_s2_f * df_f;

        for (size_t k = 1; k < bin_count_; ++k) {
            float f = static_cast<float>(k) * df_f;
            if (f < 20.0f || f > 20000.0f) continue;
            float re = fft_buf_[2 * k];
            float im = fft_buf_[2 * k + 1];
            float p_bin = (re * re + im * im) * bin_scale;
            float prob = p_bin * inv_tot_p;
            if (prob > 1.0e-12f) {
                entropy -= prob * std::log(prob);
            }
            float df_c = f - centroid;
            bandwidth_var += df_c * df_c * prob;
            cum_p += p_bin;
            if (!found_rolloff && cum_p >= target_rolloff) {
                rolloff85 = f;
                found_rolloff = true;
            }
        }
        entropy /= std::log(static_cast<float>(active_bins));
    }

    float flatness = 0.0f;
    if (active_bins > 0 && lin_mag_sum > 1.0e-12f) {
        float inv_ab = 1.0f / static_cast<float>(active_bins);
        float geom = std::exp(log_mag_sum * inv_ab);
        float arith = lin_mag_sum * inv_ab;
        flatness = std::max(0.0f, std::min(1.0f, geom / arith));
    }

    // Peak detection with quadratic (parabolic) log-magnitude interpolation
    struct CandidatePeak {
        size_t bin;
        double freq;
        double spl;
        double dbfs;
        double prom;
    };
    CandidatePeak top_peaks[kMaxFftPeaks];
    size_t peak_count = 0;

    for (size_t k = 2; k + 2 < bin_count_; ++k) {
        double f = static_cast<double>(k) * df;
        if (f < 20.0 || f > 20000.0) continue;
        float v = mag_db_spl_[k];
        if (!std::isfinite(v)) continue;
        if (v > mag_db_spl_[k - 1] && v >= mag_db_spl_[k + 1]) {
            // Local background median/average +/- 6..12 bins
            double bg_sum = 0.0;
            size_t bg_cnt = 0;
            for (int off = -12; off <= 12; ++off) {
                if (off >= -3 && off <= 3) continue;
                int idx = static_cast<int>(k) + off;
                if (idx >= 1 && idx < static_cast<int>(bin_count_) && std::isfinite(mag_db_spl_[idx])) {
                    bg_sum += static_cast<double>(mag_db_spl_[idx]);
                    ++bg_cnt;
                }
            }
            double bg = (bg_cnt > 0) ? (bg_sum / static_cast<double>(bg_cnt)) : v;
            double prom = static_cast<double>(v) - bg;

            // Parabolic interpolation around peak bin
            double y_m1 = static_cast<double>(mag_db_spl_[k - 1]);
            double y_0  = static_cast<double>(mag_db_spl_[k]);
            double y_p1 = static_cast<double>(mag_db_spl_[k + 1]);
            double denom = (y_m1 - 2.0 * y_0 + y_p1);
            double delta = (std::fabs(denom) > 1e-12) ? (0.5 * (y_m1 - y_p1) / denom) : 0.0;
            delta = std::max(-0.5, std::min(0.5, delta));

            double interp_freq = (static_cast<double>(k) + delta) * df;
            double interp_spl  = y_0 - 0.25 * (y_m1 - y_p1) * delta;
            double interp_dbfs = static_cast<double>(mag_dbfs_[k]) + (interp_spl - y_0);

            // Keep top kMaxFftPeaks sorted by SPL descending
            if (peak_count < kMaxFftPeaks || interp_spl > top_peaks[peak_count - 1].spl) {
                size_t pos = (peak_count < kMaxFftPeaks) ? peak_count++ : (kMaxFftPeaks - 1);
                top_peaks[pos] = {k, interp_freq, interp_spl, interp_dbfs, prom};
                while (pos > 0 && top_peaks[pos].spl > top_peaks[pos - 1].spl) {
                    std::swap(top_peaks[pos], top_peaks[pos - 1]);
                    --pos;
                }
            }
        }
    }

    snapshot_.fft_size = fft_size_;
    snapshot_.bin_count = bin_count_;
    snapshot_.bin_width_hz = df;
    snapshot_.coherent_gain = coherent_gain_;
    snapshot_.enbw_bins = enbw_bins_;
    snapshot_.enbw_hz = enbw_hz_;
    snapshot_.peak_count = static_cast<uint8_t>(peak_count);
    for (size_t i = 0; i < peak_count; ++i) {
        snapshot_.peaks[i].frequency_hz = top_peaks[i].freq;
        snapshot_.peaks[i].level_db_spl = top_peaks[i].spl;
        snapshot_.peaks[i].level_dbfs = top_peaks[i].dbfs;
        snapshot_.peaks[i].prominence_db = top_peaks[i].prom;
    }

    // Harmonic analysis & THD around strongest peak
    snapshot_.fundamental_hz = (peak_count > 0) ? top_peaks[0].freq : NAN;
    snapshot_.harmonic_count = 0;
    snapshot_.thd_percent = NAN;
    double harm_power_sum = 0.0;
    double fund_power = 0.0;

    if (peak_count > 0 && top_peaks[0].freq >= 40.0) {
        double f0 = top_peaks[0].freq;
        size_t b0 = static_cast<size_t>(std::llround(f0 / df));
        auto band_power = [&](size_t center_bin, int half_width) -> double {
            double p = 0.0;
            for (int d = -half_width; d <= half_width; ++d) {
                int idx = static_cast<int>(center_bin) + d;
                if (idx >= 1 && idx < static_cast<int>(bin_count_)) {
                    double v = static_cast<double>(prev_mag_lin_[idx]);
                    p += v * v;
                }
            }
            return p;
        };

        fund_power = band_power(b0, 2);
        if (fund_power > math::kMinEnergyPa2) {
            uint8_t h_found = 0;
            for (int h = 2; h <= static_cast<int>(kMaxHarmonics); ++h) {
                double fh = f0 * static_cast<double>(h);
                if (fh >= fs_hz_ * 0.48) break;
                size_t bh = static_cast<size_t>(std::llround(fh / df));
                double ph = band_power(bh, 2);
                harm_power_sum += ph;
                if (ph > fund_power * 1.0e-4) { // within -40 dB of fundamental
                    ++h_found;
                }
            }
            snapshot_.harmonic_count = h_found;
            snapshot_.thd_percent = 100.0 * std::sqrt(harm_power_sum / fund_power);
        }
    }
    snapshot_.valid = true;

    descriptors_.centroid_hz = centroid;
    descriptors_.bandwidth_hz = std::sqrt(std::max(0.0f, bandwidth_var));
    descriptors_.rolloff_85_hz = rolloff85;
    descriptors_.flatness = flatness;
    descriptors_.flux = std::sqrt(flux_sum);
    descriptors_.entropy = std::max(0.0f, std::min(1.0f, entropy));
    descriptors_.dominant_freq_hz = (peak_count > 0) ? static_cast<float>(top_peaks[0].freq) : 0.0f;
    descriptors_.tonal_prominence_db = (peak_count > 0) ? static_cast<float>(top_peaks[0].prom) : 0.0f;
    descriptors_.harmonic_count = snapshot_.harmonic_count;
    descriptors_.harmonic_ratio =
        (total_power_pa2 > 1.0e-30f)
            ? static_cast<float>(std::min(1.0, (fund_power + harm_power_sum) / static_cast<double>(total_power_pa2)))
            : 0.0f;
    descriptors_.valid = true;
}

} // namespace suara
