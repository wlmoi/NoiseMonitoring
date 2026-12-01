#ifndef SUARA_ACOUSTIC_ENGINE_H
#define SUARA_ACOUSTIC_ENGINE_H

#include "suara_types.h"
#include "acoustic_math.h"
#include "weighting_filters.h"
#include "time_weighting.h"
#include "octave_analyzer.h"
#include "fft_analyzer.h"
#include "waveform.h"
#include "statistical_acoustics.h"
#include "exposure_analysis.h"
#include "noise_floor.h"
#include "event_detector.h"
#include "tonal_analysis.h"
#include "filter_optimizer.h"
#include "calibration_engine.h"
#include "uncertainty_engine.h"

namespace suara {

struct SelfTestConfig {
    SelfTestSignalType signal_type = SelfTestSignalType::NONE;
    double             frequency_hz = 1000.0;
    double             target_spl_db = 94.0;
    double             burst_duty_cycle = 0.1;
};

struct AcousticEngineConfig {
    double          sample_rate_hz    = static_cast<double>(kSampleRateHz);
    uint16_t        fft_size          = static_cast<uint16_t>(kDefaultFftSize);
    IntervalId      primary_interval  = IntervalId::INT_60S;
    IntegrationMode integration_mode  = IntegrationMode::ROLLING;
    double          settling_time_s   = 1.0;
    bool            environment_verified = false;
};

// ============================================================================
// SUARA Unified Acoustic Metrology & DSP Pipeline Engine
// ============================================================================
// - Zero heap allocations during process_block() hot path!
// - Processes 512-sample PCM24 blocks (or arbitrary block sizes via internal chunking)
// - Maintains a SINGLE MeasurementRecord source of truth for Web UI, MQTT
//   (legacy + v2), Data Logger, Terminal CLI, and Edge AI / Sensor Fusion.
// - Supports isolated DIGITAL_SELF_TEST signal injection (sets
//   record.self_test_active = true so live telemetry/logging can quarantine it).
// - Tracks all 18 QualityFlags bitmask states transparently.
// ============================================================================
class AcousticEngine {
public:
    AcousticEngine();

    bool init(const AcousticEngineConfig& cfg = AcousticEngineConfig{});
    void reset_measurements();

    // ---- Main real-time audio processing entry point ----
    // Accepts signed 24-bit PCM samples (sign-extended in int32_t) and metadata.
    // Populates latest MeasurementRecord and returns const reference.
    const MeasurementRecord& process_block(
        const int32_t*        pcm24,
        const AudioBlockMeta& meta,
        uint64_t              epoch_ms = 0,
        int                   local_hour_0_23 = -1
    );

    // ---- Isolated DIGITAL_SELF_TEST mode ----
    // Generates deterministic PCM24 block using active nominal/calibrated scaling
    // and processes it with self_test_active = true.
    void configure_self_test(const SelfTestConfig& cfg);
    bool self_test_active() const { return self_test_cfg_.signal_type != SelfTestSignalType::NONE; }
    const MeasurementRecord& process_self_test_block(
        size_t   sample_count = kBlockSizeSamples,
        uint64_t timestamp_us = 0
    );

    // ---- Configuration & runtime controls ----
    void set_primary_interval(IntervalId id) { cfg_.primary_interval = id; }
    void set_integration_mode(IntegrationMode mode);
    void set_environment_verified(bool verified);
    void set_storage_failure_flag(bool failed) { storage_failure_ = failed; }
    void set_profile_mismatch_flag(bool mismatch) { profile_mismatch_ = mismatch; }
    void set_reference_unavailable_flag(bool unavail) { reference_unavailable_ = unavail; }

    // Calibration management (syncs WeightingFilterBank, NoiseFloor, Uncertainty)
    bool load_calibration_profile(const CalibrationProfile& profile);
    bool rollback_calibration();
    bool start_mode_b_calibration(const ModeBCalConfig& cfg, uint64_t now_epoch_s = 0);
    void abort_calibration();
    OptimizerResult run_mode_c_calibration(
        const FreqResponsePoint* train_pts,
        size_t                   train_count,
        const FreqResponsePoint* val_pts,
        size_t                   val_count,
        const OptimizerConfig&   opt_cfg,
        uint64_t                 now_epoch_s = 0,
        const char*              note = nullptr
    );

    // ---- Read-only subsystem accessors (for UI, Terminal, Telemetry, Tests) ----
    const MeasurementRecord&      latest_record() const { return record_; }
    const CalibrationEngine&      calibration() const { return calibration_; }
    const WeightingFilterBank&    weighting() const { return weighting_; }
    const TimeWeightingProcessor& time_weighting() const { return time_weighting_; }
    const OctaveAnalyzer&         octave() const { return octave_; }
    const FftAnalyzer&            fft() const { return fft_; }
    WaveformCapture&              waveform() { return waveform_; }
    const WaveformCapture&        waveform() const { return waveform_; }
    const StatisticalAcoustics&   statistics() const { return statistics_; }
    const ExposureAnalyzer&       exposure() const { return exposure_; }
    const NoiseFloorTracker&      noise_floor() const { return noise_floor_; }
    EventDetector&                event_detector() { return event_detector_; }
    const EventDetector&          event_detector() const { return event_detector_; }
    const TonalAnalyzer&          tonal() const { return tonal_; }
    UncertaintyEngine&            uncertainty() { return uncertainty_; }
    const UncertaintyEngine&      uncertainty() const { return uncertainty_; }

private:
    void sync_after_calibration_change();
    void generate_self_test_pcm24(int32_t* out_pcm24, size_t count);
    uint32_t evaluate_quality_flags(
        const AudioBlockMeta& meta,
        uint64_t              epoch_ms,
        bool                  settling,
        bool                  clipped_this_block
    ) const;

    AcousticEngineConfig   cfg_;
    SelfTestConfig         self_test_cfg_;
    uint64_t               self_test_sample_idx_;
    uint32_t               prng_state_;
    double                 pink_b0_, pink_b1_, pink_b2_, pink_b3_, pink_b4_, pink_b5_, pink_b6_;

    // Subsystems
    WeightingFilterBank    weighting_;
    TimeWeightingProcessor time_weighting_;
    OctaveAnalyzer         octave_;
    FftAnalyzer            fft_;
    WaveformCapture        waveform_;
    StatisticalAcoustics   statistics_;
    ExposureAnalyzer       exposure_;
    NoiseFloorTracker      noise_floor_;
    EventDetector          event_detector_;
    TonalAnalyzer          tonal_;
    CalibrationEngine      calibration_;
    UncertaintyEngine      uncertainty_;

    // Preallocated float32 scratch buffers for zero-heap hardware-FPU / ESP-DSP block processing
    float                  buf_raw_norm_[kBlockSizeSamples];
    float                  buf_pz_[kBlockSizeSamples];
    float                  buf_pa_[kBlockSizeSamples];
    float                  buf_pc_[kBlockSizeSamples];
    int32_t                buf_selftest_[kBlockSizeSamples];

    // Running integrity & diagnostic counters
    uint64_t               total_samples_processed_;
    uint64_t               total_clipped_samples_;
    uint64_t               prev_dropped_total_;
    uint64_t               prev_overruns_total_;
    double                 dbfs_sq_acc_;
    double                 dbfs_peak_acc_;
    uint64_t               dbfs_samps_acc_;
    double                 last_dbfs_rms_1s_;
    double                 last_dbfs_peak_1s_;
    double                 last_dc_mean_norm_;
    double                 stat_accum_dt_;

    // External condition latches
    bool                   storage_failure_;
    bool                   profile_mismatch_;
    bool                   reference_unavailable_;

    MeasurementRecord      record_;
};

} // namespace suara

#endif // SUARA_ACOUSTIC_ENGINE_H
