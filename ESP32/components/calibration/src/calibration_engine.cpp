#include "calibration_engine.h"
#include "weighting_coeffs.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace suara {

CalibrationEngine::CalibrationEngine()
    : fs_hz_(static_cast<double>(kSampleRateHz)),
      has_previous_(false),
      state_(CalWizardState::IDLE),
      start_epoch_s_(0),
      subwin_fill_(0),
      acq_win_count_(0),
      acq_rms_sum_sq_(0.0),
      acq_samples_(0),
      candidate_pa_per_norm_(0.0),
      val_rms_sum_sq_(0.0),
      val_samples_(0),
      snr_sum_db_(0.0),
      thd_sum_pct_(0.0),
      freq_sum_hz_(0.0)
{
    std::memset(&active_, 0, sizeof(active_));
    std::memset(&previous_, 0, sizeof(previous_));
    std::memset(&diag_b_, 0, sizeof(diag_b_));
    init(fs_hz_);
}

void CalibrationEngine::init(double sample_rate_hz) {
    fs_hz_ = (sample_rate_hz > 0.0) ? sample_rate_hz : static_cast<double>(kSampleRateHz);
    cal_dc_blocker_.configure(coeffs::kDcBlockerSos, coeffs::kDcBlockerSosCount);
    active_ = make_factory_profile(0);
    has_previous_ = false;
    state_ = CalWizardState::IDLE;
}

CalibrationProfile CalibrationEngine::make_factory_profile(uint64_t now_epoch_s) {
    CalibrationProfile p{};
    std::memset(&p, 0, sizeof(p));
    p.schema_version = 1;
    p.profile_id = 1;
    p.revision = 1;
    p.mode = CalibrationMode::MODE_A_FACTORY_ESTIMATE;
    p.created_epoch_s = now_epoch_s;
    p.valid_until_epoch_s = 0;
    std::snprintf(p.mic_id, sizeof(p.mic_id), "INMP441-NOMINAL");
    std::snprintf(p.calibrator_model, sizeof(p.calibrator_model), "NONE (FACTORY ESTIMATE)");
    std::snprintf(p.calibrator_serial, sizeof(p.calibrator_serial), "N/A");
    std::snprintf(p.operator_note, sizeof(p.operator_note), "Nominal -26 dBFS @ 94 dB SPL; uncalibrated");

    p.sensitivity_dbfs_at_94db = kInmp441NominalSensDbfs;
    p.reference_spl_db = kInmp441NominalRefSpl;
    p.pa_per_norm_unit = math::compute_pa_per_norm_unit(p.sensitivity_dbfs_at_94db, p.reference_spl_db);
    p.level_offset_db = 0.0;

    p.comp_sos_count = 0;
    p.comp_enabled = false;
    p.comp_max_pole_radius = 0.0;
    p.comp_max_gain_db = 0.0;

    p.validation_passed = false;
    p.validation_1khz_error_db = NAN;
    p.validation_max_band_error_db = NAN;
    p.validation_rms_band_error_db = NAN;
    p.drift_from_previous_db = 0.0;

    p.validated_min_spl_db = 40.0;
    p.validated_max_spl_db = 115.0;
    p.validated_min_freq_hz = 63.0;
    p.validated_max_freq_hz = 8000.0;

    p.crc32 = math::calibration_profile_crc32(p);
    return p;
}

bool CalibrationEngine::load_profile(const CalibrationProfile& profile) {
    if (profile.schema_version != 1) {
        return false;
    }
    uint32_t expected_crc = math::calibration_profile_crc32(profile);
    if (expected_crc != profile.crc32) {
        return false;
    }
    if (!std::isfinite(profile.pa_per_norm_unit) || profile.pa_per_norm_unit <= 0.0) {
        return false;
    }
    if (profile.comp_enabled) {
        if (profile.comp_sos_count == 0 || profile.comp_sos_count > kMaxCompSosSections) {
            return false;
        }
        math::BiquadCascade check;
        if (!check.configure(profile.comp_sos, profile.comp_sos_count) || !check.is_stable(0.995)) {
            return false;
        }
    }
    activate_profile(profile);
    return true;
}

void CalibrationEngine::activate_profile(const CalibrationProfile& candidate) {
    previous_ = active_;
    has_previous_ = true;
    active_ = candidate;
}

bool CalibrationEngine::rollback() {
    if (!has_previous_) {
        return false;
    }
    std::swap(active_, previous_);
    return true;
}

bool CalibrationEngine::is_profile_expired(uint64_t now_epoch_s) const {
    if (now_epoch_s == 0 || active_.valid_until_epoch_s == 0) {
        return false;
    }
    return now_epoch_s > active_.valid_until_epoch_s;
}

bool CalibrationEngine::start_mode_b(const ModeBCalConfig& cfg, uint64_t now_epoch_s) {
    cfg_b_ = cfg;
    start_epoch_s_ = now_epoch_s;
    state_ = CalWizardState::MODE_B_ACQUIRING;

    std::memset(&diag_b_, 0, sizeof(diag_b_));
    diag_b_.state = state_;
    diag_b_.detected_freq_hz = NAN;
    diag_b_.tone_snr_db = NAN;
    diag_b_.thd_percent = NAN;
    diag_b_.stability_pp_db = NAN;
    diag_b_.measured_dbfs_rms = NAN;
    diag_b_.estimated_pa_per_norm = NAN;
    diag_b_.validation_error_db = NAN;
    diag_b_.drift_from_previous_db = NAN;
    std::snprintf(diag_b_.status_message, sizeof(diag_b_.status_message), "Acquiring 1 kHz calibration tone...");

    cal_dc_blocker_.reset();
    subwin_fill_ = 0;
    acq_win_count_ = 0;
    acq_rms_sum_sq_ = 0.0;
    acq_samples_ = 0;
    candidate_pa_per_norm_ = 0.0;
    val_rms_sum_sq_ = 0.0;
    val_samples_ = 0;
    snr_sum_db_ = 0.0;
    thd_sum_pct_ = 0.0;
    freq_sum_hz_ = 0.0;
    return true;
}

void CalibrationEngine::abort() {
    state_ = CalWizardState::IDLE;
    diag_b_.state = state_;
    std::snprintf(diag_b_.status_message, sizeof(diag_b_.status_message), "Calibration aborted; active profile preserved");
}

double CalibrationEngine::goertzel_power(const double* x, size_t n, double freq_hz) const {
    // Hann-windowed Goertzel tone power estimator (normalized to mean-square amplitude)
    double w = 2.0 * math::kPi * freq_hz / fs_hz_;
    double coeff = 2.0 * std::cos(w);
    double s0 = 0.0, s1 = 0.0, s2 = 0.0;
    double inv_n = 1.0 / static_cast<double>(n);
    double sum_w = 0.0;

    for (size_t i = 0; i < n; ++i) {
        double win = 0.5 * (1.0 - std::cos(2.0 * math::kPi * static_cast<double>(i) * inv_n));
        sum_w += win;
        s0 = x[i] * win + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    double re = s1 - s2 * std::cos(w);
    double im = s2 * std::sin(w);
    // Single-sided RMS^2 = 2 * (re^2 + im^2) / (sum_w)^2
    return 2.0 * (re * re + im * im) / (sum_w * sum_w);
}

CalibrationEngine::SubWindowMetrics CalibrationEngine::analyze_tone_window(
    const double* x_norm,
    size_t        n,
    double        target_hz
) const {
    SubWindowMetrics m{};
    double bb_sq = 0.0;
    for (size_t i = 0; i < n; ++i) {
        bb_sq += x_norm[i] * x_norm[i];
    }
    double bb_ms = bb_sq / static_cast<double>(n);
    m.broadband_rms_norm = std::sqrt(bb_ms);

    // Coarse-to-fine frequency search around target_hz +/- 40 Hz
    double best_f = target_hz;
    double best_p = 0.0;
    for (double f = target_hz - 40.0; f <= target_hz + 40.0; f += 5.0) {
        double p = goertzel_power(x_norm, n, f);
        if (p > best_p) {
            best_p = p;
            best_f = f;
        }
    }
    double fine_center = best_f;
    for (double f = fine_center - 5.0; f <= fine_center + 5.0; f += 0.5) {
        double p = goertzel_power(x_norm, n, f);
        if (p > best_p) {
            best_p = p;
            best_f = f;
        }
    }

    m.tone_freq_hz = best_f;
    m.tone_rms_norm = std::sqrt(best_p);

    // Harmonics 2..5
    double harm_p = 0.0;
    for (int h = 2; h <= 5; ++h) {
        double fh = best_f * static_cast<double>(h);
        if (fh < fs_hz_ * 0.45) {
            harm_p += goertzel_power(x_norm, n, fh);
        }
    }
    m.thd_percent = (best_p > 1e-20) ? (100.0 * std::sqrt(harm_p / best_p)) : 100.0;

    // Out-of-tone noise power = broadband mean-square minus fundamental power
    double noise_p = std::max(bb_ms - best_p, 1.0e-18);
    m.snr_db = (best_p > 1e-20) ? (10.0 * std::log10(best_p / noise_p)) : -100.0;
    return m;
}

bool CalibrationEngine::feed_mode_b_pcm24(
    const int32_t* pcm24,
    size_t         count,
    uint64_t       dropped_in_block,
    uint64_t       now_epoch_s
) {
    if (state_ != CalWizardState::MODE_B_ACQUIRING &&
        state_ != CalWizardState::MODE_B_VALIDATING) {
        return false;
    }
    if (!pcm24 || count == 0) {
        return false;
    }

    diag_b_.dropped_samples += dropped_in_block;

    const uint64_t target_acq_samps = static_cast<uint64_t>(std::llround(cfg_b_.acquisition_duration_s * fs_hz_));
    const uint64_t target_val_samps = static_cast<uint64_t>(std::llround(cfg_b_.validation_duration_s * fs_hz_));

    for (size_t i = 0; i < count; ++i) {
        if (math::is_pcm24_clipped(pcm24[i])) {
            ++diag_b_.clipped_samples;
        }
        double x = cal_dc_blocker_.process_sample(math::pcm24_to_norm(pcm24[i]));

        if (state_ == CalWizardState::MODE_B_ACQUIRING) {
            acq_rms_sum_sq_ += x * x;
            ++acq_samples_;

            subwin_buf_[subwin_fill_++] = x;
            if (subwin_fill_ >= kSubWinSamples) {
                SubWindowMetrics sw = analyze_tone_window(subwin_buf_, kSubWinSamples, cfg_b_.target_tone_hz);
                if (acq_win_count_ < kMaxSubWindows) {
                    acq_dbfs_windows_[acq_win_count_] = math::norm_rms_to_dbfs_aes17(sw.tone_rms_norm);
                    ++acq_win_count_;
                }
                snr_sum_db_ += sw.snr_db;
                thd_sum_pct_ += sw.thd_percent;
                freq_sum_hz_ += sw.tone_freq_hz;
                subwin_fill_ = 0;
            }

            if (acq_samples_ >= target_acq_samps) {
                // Evaluate acquisition diagnostics
                double inv_w = (acq_win_count_ > 0) ? (1.0 / static_cast<double>(acq_win_count_)) : 0.0;
                diag_b_.detected_freq_hz = freq_sum_hz_ * inv_w;
                diag_b_.tone_snr_db = snr_sum_db_ * inv_w;
                diag_b_.thd_percent = thd_sum_pct_ * inv_w;

                // Stability peak-to-peak across 100 ms sub-windows (skip first 2 settling windows if >= 5)
                size_t start_w = (acq_win_count_ >= 5) ? 2 : 0;
                double mn = 1.0e9, mx = -1.0e9;
                for (size_t w = start_w; w < acq_win_count_; ++w) {
                    if (std::isfinite(acq_dbfs_windows_[w])) {
                        mn = std::min(mn, acq_dbfs_windows_[w]);
                        mx = std::max(mx, acq_dbfs_windows_[w]);
                    }
                }
                diag_b_.stability_pp_db = (mx >= mn) ? (mx - mn) : NAN;

                double rms_norm = std::sqrt(acq_rms_sum_sq_ / static_cast<double>(acq_samples_));
                diag_b_.measured_dbfs_rms = math::norm_rms_to_dbfs_aes17(rms_norm);

                diag_b_.tone_detected = std::isfinite(diag_b_.detected_freq_hz) &&
                                        (std::fabs(diag_b_.detected_freq_hz - cfg_b_.target_tone_hz) <= cfg_b_.freq_tolerance_hz) &&
                                        std::isfinite(diag_b_.measured_dbfs_rms) &&
                                        (diag_b_.measured_dbfs_rms > -60.0);
                diag_b_.stability_ok = std::isfinite(diag_b_.stability_pp_db) &&
                                       (diag_b_.stability_pp_db <= cfg_b_.max_stability_pp_db);
                diag_b_.snr_ok = std::isfinite(diag_b_.tone_snr_db) &&
                                 (diag_b_.tone_snr_db >= cfg_b_.min_snr_db);
                diag_b_.thd_ok = std::isfinite(diag_b_.thd_percent) &&
                                 (diag_b_.thd_percent <= cfg_b_.max_thd_percent);
                diag_b_.integrity_ok = (diag_b_.clipped_samples == 0) && (diag_b_.dropped_samples == 0);

                if (!diag_b_.tone_detected || !diag_b_.stability_ok || !diag_b_.snr_ok ||
                    !diag_b_.thd_ok || !diag_b_.integrity_ok) {
                    state_ = CalWizardState::COMPLETED_REJECTED;
                    diag_b_.state = state_;
                    diag_b_.accepted = false;
                    std::snprintf(
                        diag_b_.status_message, sizeof(diag_b_.status_message),
                        "Rejected: tone=%d stab=%.2fdB snr=%.1fdB thd=%.1f%% clip=%llu drop=%llu",
                        diag_b_.tone_detected ? 1 : 0,
                        diag_b_.stability_pp_db,
                        diag_b_.tone_snr_db,
                        diag_b_.thd_percent,
                        static_cast<unsigned long long>(diag_b_.clipped_samples),
                        static_cast<unsigned long long>(diag_b_.dropped_samples)
                    );
                    return true;
                }

                // Estimate single sensitivity gain: p_ref / rms_norm
                double p_ref_rms = kReferencePressurePa * std::pow(10.0, cfg_b_.reference_spl_db / 20.0);
                candidate_pa_per_norm_ = p_ref_rms / rms_norm;
                diag_b_.estimated_pa_per_norm = candidate_pa_per_norm_;
                diag_b_.drift_from_previous_db = 20.0 * std::log10(candidate_pa_per_norm_ / active_.pa_per_norm_unit);

                // Transition to independent validation window!
                state_ = CalWizardState::MODE_B_VALIDATING;
                diag_b_.state = state_;
                val_rms_sum_sq_ = 0.0;
                val_samples_ = 0;
                std::snprintf(diag_b_.status_message, sizeof(diag_b_.status_message),
                              "Validating candidate sensitivity on independent window...");
            }
        } else if (state_ == CalWizardState::MODE_B_VALIDATING) {
            double p_cand = x * candidate_pa_per_norm_;
            val_rms_sum_sq_ += p_cand * p_cand;
            ++val_samples_;

            if (val_samples_ >= target_val_samps) {
                diag_b_.integrity_ok = (diag_b_.clipped_samples == 0) && (diag_b_.dropped_samples == 0);
                double val_spl = math::mean_square_pa_to_db_spl(
                    val_rms_sum_sq_ / static_cast<double>(val_samples_)
                );
                diag_b_.validation_error_db = val_spl - cfg_b_.reference_spl_db;
                diag_b_.validation_ok = diag_b_.integrity_ok &&
                                        std::isfinite(diag_b_.validation_error_db) &&
                                        (std::fabs(diag_b_.validation_error_db) <= cfg_b_.max_validation_err_db);

                if (!diag_b_.validation_ok) {
                    state_ = CalWizardState::COMPLETED_REJECTED;
                    diag_b_.state = state_;
                    diag_b_.accepted = false;
                    std::snprintf(diag_b_.status_message, sizeof(diag_b_.status_message),
                                  "Validation failed: err=%.3f dB (limit +/-%.2f dB); active profile preserved",
                                  diag_b_.validation_error_db, cfg_b_.max_validation_err_db);
                    return true;
                }

                // Construct & activate new versioned Mode B CalibrationProfile
                CalibrationProfile prof = active_;
                prof.schema_version = 1;
                prof.profile_id = active_.profile_id + 1;
                prof.revision = active_.revision + 1;
                prof.mode = CalibrationMode::MODE_B_SINGLE_POINT_1KHZ;
                prof.created_epoch_s = (now_epoch_s > 0) ? now_epoch_s : start_epoch_s_;
                prof.valid_until_epoch_s = (prof.created_epoch_s > 0)
                                               ? (prof.created_epoch_s + 365ULL * 86400ULL)
                                               : 0;
                std::snprintf(prof.calibrator_model, sizeof(prof.calibrator_model), "%s", cfg_b_.calibrator_model);
                std::snprintf(prof.calibrator_serial, sizeof(prof.calibrator_serial), "%s", cfg_b_.calibrator_serial);
                std::snprintf(prof.operator_note, sizeof(prof.operator_note), "%s", cfg_b_.operator_note);

                prof.reference_spl_db = cfg_b_.reference_spl_db;
                prof.sensitivity_dbfs_at_94db = diag_b_.measured_dbfs_rms - (cfg_b_.reference_spl_db - 94.0);
                prof.pa_per_norm_unit = candidate_pa_per_norm_;
                prof.level_offset_db = prof.sensitivity_dbfs_at_94db - kInmp441NominalSensDbfs;

                // Mode B clears any stale Mode C EQ filter unless Mode C is subsequently run
                prof.comp_enabled = false;
                prof.comp_sos_count = 0;
                prof.comp_max_pole_radius = 0.0;
                prof.comp_max_gain_db = 0.0;

                prof.validation_passed = true;
                prof.validation_1khz_error_db = diag_b_.validation_error_db;
                prof.drift_from_previous_db = diag_b_.drift_from_previous_db;
                prof.crc32 = math::calibration_profile_crc32(prof);

                activate_profile(prof);

                state_ = CalWizardState::COMPLETED_PASSED;
                diag_b_.state = state_;
                diag_b_.accepted = true;
                std::snprintf(diag_b_.status_message, sizeof(diag_b_.status_message),
                              "Mode B PASSED: sens=%.2f dBFS@94dB, val_err=%.3f dB, drift=%.2f dB",
                              prof.sensitivity_dbfs_at_94db, diag_b_.validation_error_db, diag_b_.drift_from_previous_db);
                return true;
            }
        }
    }

    return false;
}

OptimizerResult CalibrationEngine::run_mode_c(
    const FreqResponsePoint* train_pts,
    size_t                   train_count,
    const FreqResponsePoint* val_pts,
    size_t                   val_count,
    const OptimizerConfig&   opt_cfg,
    uint64_t                 now_epoch_s,
    const char*              note
) {
    state_ = CalWizardState::MODE_C_OPTIMIZING;
    FilterOptimizer opt;
    OptimizerConfig cfg = opt_cfg;
    cfg.fs_hz = fs_hz_;

    OptimizerResult res = opt.optimize(train_pts, train_count, val_pts, val_count, cfg);
    if (!res.success) {
        state_ = CalWizardState::COMPLETED_REJECTED;
        return res;
    }

    CalibrationProfile prof = active_;
    prof.schema_version = 1;
    prof.profile_id = active_.profile_id + 1;
    prof.revision = active_.revision + 1;
    prof.mode = CalibrationMode::MODE_C_FREQUENCY_RESPONSE_EQ;
    if (now_epoch_s > 0) {
        prof.created_epoch_s = now_epoch_s;
        prof.valid_until_epoch_s = now_epoch_s + 365ULL * 86400ULL;
    }
    if (note) {
        std::snprintf(prof.operator_note, sizeof(prof.operator_note), "%s", note);
    }

    prof.comp_sos_count = res.sos_count;
    prof.comp_enabled = true;
    for (uint8_t i = 0; i < res.sos_count; ++i) {
        prof.comp_sos[i] = res.sos[i];
    }
    prof.comp_max_pole_radius = res.max_pole_radius;
    prof.comp_max_gain_db = res.max_abs_gain_db;
    prof.validation_passed = true;
    prof.validation_max_band_error_db = res.val_max_after_db;
    prof.validation_rms_band_error_db = res.val_rms_after_db;
    prof.crc32 = math::calibration_profile_crc32(prof);

    activate_profile(prof);
    state_ = CalWizardState::COMPLETED_PASSED;
    return res;
}

} // namespace suara
