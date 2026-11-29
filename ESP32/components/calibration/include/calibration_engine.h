#ifndef SUARA_CALIBRATION_ENGINE_H
#define SUARA_CALIBRATION_ENGINE_H

#include "suara_common_types.h"
#include "acoustic_math.h"
#include "filter_optimizer.h"

namespace suara {

enum class CalWizardState : uint8_t {
    IDLE = 0,
    MODE_B_ACQUIRING = 1,
    MODE_B_VALIDATING = 2,
    MODE_C_OPTIMIZING = 3,
    COMPLETED_PASSED = 4,
    COMPLETED_REJECTED = 5
};

struct ModeBCalConfig {
    double   reference_spl_db       = 94.0;   // 94.0 dB or 114.0 dB SPL
    double   target_tone_hz         = 1000.0;
    double   freq_tolerance_hz      = 25.0;   // Acceptable 1 kHz calibrator tone tolerance
    double   acquisition_duration_s = 3.0;    // Calibration estimation window
    double   validation_duration_s  = 2.0;    // Separate independent validation window
    double   max_stability_pp_db    = 0.20;   // <= 0.2 dB stability requirement
    double   min_snr_db             = 20.0;   // >= 20 dB SNR requirement
    double   max_thd_percent        = 5.0;    // Harmonic distortion cap
    double   max_validation_err_db  = 0.25;   // Post-cal independent verification gate
    char     calibrator_model[32]   = "IEC 60942 Calibrator";
    char     calibrator_serial[32]  = "UNSPECIFIED";
    char     operator_note[64]      = "";
};

struct ModeBCalDiagnostics {
    CalWizardState state;
    double         detected_freq_hz;
    double         tone_snr_db;
    double         thd_percent;
    double         stability_pp_db;
    double         measured_dbfs_rms;
    double         estimated_pa_per_norm;
    double         validation_error_db;
    double         drift_from_previous_db;
    uint64_t       clipped_samples;
    uint64_t       dropped_samples;
    bool           tone_detected;
    bool           stability_ok;
    bool           snr_ok;
    bool           thd_ok;
    bool           integrity_ok;
    bool           validation_ok;
    bool           accepted;
    char           status_message[128];
};

// ============================================================================
// On-Device Automatic Calibration Engine (Modes A, B, and C)
// ============================================================================
// - Mode A: Factory Estimate (-26 dBFS @ 94 dB SPL nominal INMP441, flagged
//           UNCALIBRATED | FACTORY_ESTIMATE, no hidden EQ!)
// - Mode B: Automatic 1 kHz 94/114 dB SPL sensitivity calibration with tone
//           detection, stability <=0.2 dB, SNR >=20 dB, THD/harmonic check,
//           zero clip/drop check, and separate independent validation window.
// - Mode C: Multi-frequency reference calibration -> bounded 4..8 SOS
//           parametric EQ synthesis via FilterOptimizer + independent validation.
// - Versioned CalibrationProfile with IEEE CRC32 integrity, atomic swap on
//   pass, rollback to previous profile, and drift tracking.
// - NEVER corrupts active profile if calibration fails!
// ============================================================================
class CalibrationEngine {
public:
    CalibrationEngine();

    void init(double sample_rate_hz = static_cast<double>(kSampleRateHz));

    // Construct a verified Mode A factory-estimate profile
    static CalibrationProfile make_factory_profile(uint64_t now_epoch_s = 0);

    // Load a persisted profile (verifies CRC32 and filter stability before activating)
    bool load_profile(const CalibrationProfile& profile);

    // Roll back to previous active profile (if available)
    bool rollback();
    bool has_rollback() const { return has_previous_; }

    const CalibrationProfile& active_profile() const { return active_; }
    const CalibrationProfile& previous_profile() const { return previous_; }

    // Check profile expiry against current epoch_s (0 if time unsynchronized)
    bool is_profile_expired(uint64_t now_epoch_s) const;

    // ---- Mode B: Automatic 1 kHz Single-Point Calibration ----
    bool start_mode_b(const ModeBCalConfig& cfg, uint64_t now_epoch_s = 0);
    void abort();

    // Feed raw PCM24 blocks while Mode B is active; returns true when finished (pass or reject)
    bool feed_mode_b_pcm24(
        const int32_t* pcm24,
        size_t         count,
        uint64_t       dropped_in_block,
        uint64_t       now_epoch_s = 0
    );

    const ModeBCalDiagnostics& mode_b_diagnostics() const { return diag_b_; }
    CalWizardState state() const { return state_; }

    // ---- Mode C: Frequency-Response SOS Compensation Calibration ----
    // Accepts 31-band (or arbitrary) training & validation frequency points:
    //   target_corr_db = reference_spl_db - device_spl_db
    OptimizerResult run_mode_c(
        const FreqResponsePoint* train_pts,
        size_t                   train_count,
        const FreqResponsePoint* val_pts,
        size_t                   val_count,
        const OptimizerConfig&   opt_cfg,
        uint64_t                 now_epoch_s = 0,
        const char*              note = nullptr
    );

private:
    struct SubWindowMetrics {
        double tone_rms_norm;
        double broadband_rms_norm;
        double tone_freq_hz;
        double snr_db;
        double thd_percent;
    };

    SubWindowMetrics analyze_tone_window(const double* x_norm, size_t n, double target_hz) const;
    double goertzel_power(const double* x, size_t n, double freq_hz) const;
    void activate_profile(const CalibrationProfile& candidate);

    double              fs_hz_;
    CalibrationProfile  active_;
    CalibrationProfile  previous_;
    bool                has_previous_;

    CalWizardState      state_;
    ModeBCalConfig      cfg_b_;
    ModeBCalDiagnostics diag_b_;
    uint64_t            start_epoch_s_;

    // Sub-window buffer for Mode B (0.25 s = 12,000 samples? Keep RAM lean: 0.1 s = 4800 floats -> 19.2 KB)
    static constexpr size_t kSubWinSamples = 4800; // 100 ms @ 48 kHz -> 10 Hz DFT resolution
    static constexpr size_t kMaxSubWindows = 64;

    double              subwin_buf_[kSubWinSamples];
    size_t              subwin_fill_;
    math::BiquadCascade cal_dc_blocker_;

    double              acq_dbfs_windows_[kMaxSubWindows];
    size_t              acq_win_count_;
    double              acq_rms_sum_sq_;
    uint64_t            acq_samples_;
    double              candidate_pa_per_norm_;

    double              val_rms_sum_sq_;
    uint64_t            val_samples_;
    double              snr_sum_db_;
    double              thd_sum_pct_;
    double              freq_sum_hz_;
};

} // namespace suara

#endif // SUARA_CALIBRATION_ENGINE_H
