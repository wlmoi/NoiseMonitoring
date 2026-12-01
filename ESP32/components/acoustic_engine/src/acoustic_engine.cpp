#include "acoustic_engine.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace suara {

AcousticEngine::AcousticEngine()
    : self_test_sample_idx_(0),
      prng_state_(0x12345678u),
      pink_b0_(0.0), pink_b1_(0.0), pink_b2_(0.0), pink_b3_(0.0),
      pink_b4_(0.0), pink_b5_(0.0), pink_b6_(0.0),
      total_samples_processed_(0),
      total_clipped_samples_(0),
      prev_dropped_total_(0),
      prev_overruns_total_(0),
      dbfs_sq_acc_(0.0),
      dbfs_peak_acc_(0.0),
      dbfs_samps_acc_(0),
      last_dbfs_rms_1s_(NAN),
      last_dbfs_peak_1s_(NAN),
      last_dc_mean_norm_(0.0),
      stat_accum_dt_(0.0),
      storage_failure_(false),
      profile_mismatch_(false),
      reference_unavailable_(false)
{
    std::memset(&record_, 0, sizeof(record_));
    init(AcousticEngineConfig{});
}

bool AcousticEngine::init(const AcousticEngineConfig& cfg) {
    cfg_ = cfg;
    if (cfg_.sample_rate_hz <= 0.0) {
        cfg_.sample_rate_hz = static_cast<double>(kSampleRateHz);
    }

    weighting_.init(cfg_.sample_rate_hz);
    weighting_.set_settling_duration_s(cfg_.settling_time_s);
    time_weighting_.init(cfg_.sample_rate_hz);
    octave_.init(cfg_.sample_rate_hz);
    if (!fft_.init(cfg_.fft_size, cfg_.sample_rate_hz)) {
        fft_.init(static_cast<uint16_t>(kDefaultFftSize), cfg_.sample_rate_hz);
    }
    waveform_.init(cfg_.sample_rate_hz);
    statistics_.reset();
    exposure_.init(cfg_.sample_rate_hz);
    exposure_.set_integration_mode(cfg_.integration_mode);
    noise_floor_.reset();
    event_detector_.reset();
    calibration_.init(cfg_.sample_rate_hz);

    sync_after_calibration_change();
    reset_measurements();
    return true;
}

void AcousticEngine::reset_measurements() {
    weighting_.reset();
    time_weighting_.reset();
    octave_.reset();
    fft_.reset();
    waveform_.reset();
    statistics_.reset();
    exposure_.reset();
    noise_floor_.reset();
    event_detector_.reset();

    total_samples_processed_ = 0;
    total_clipped_samples_ = 0;
    prev_dropped_total_ = 0;
    prev_overruns_total_ = 0;
    dbfs_sq_acc_ = 0.0;
    dbfs_peak_acc_ = 0.0;
    dbfs_samps_acc_ = 0;
    last_dbfs_rms_1s_ = NAN;
    last_dbfs_peak_1s_ = NAN;
    last_dc_mean_norm_ = 0.0;
    stat_accum_dt_ = 0.0;

    std::memset(&record_, 0, sizeof(record_));
    record_.laeq_primary_db = NAN;
    record_.lzeq_primary_db = NAN;
    record_.lceq_primary_db = NAN;
    record_.dbfs_rms_1s = NAN;
    record_.dbfs_peak_1s = NAN;
    record_.primary_interval = cfg_.primary_interval;
    record_.integration_mode = cfg_.integration_mode;
    record_.calibration_mode = calibration_.active_profile().mode;
    record_.calibration_profile_id = calibration_.active_profile().profile_id;
    record_.uncertainty = uncertainty_.evaluate(NAN);
}

void AcousticEngine::sync_after_calibration_change() {
    const CalibrationProfile& prof = calibration_.active_profile();
    weighting_.apply_calibration(prof);
    noise_floor_.set_validated_min_spl(prof.validated_min_spl_db);
    uncertainty_.populate_for_profile(prof, cfg_.environment_verified);
}

void AcousticEngine::set_integration_mode(IntegrationMode mode) {
    cfg_.integration_mode = mode;
    exposure_.set_integration_mode(mode);
}

void AcousticEngine::set_environment_verified(bool verified) {
    cfg_.environment_verified = verified;
    uncertainty_.populate_for_profile(calibration_.active_profile(), cfg_.environment_verified);
}

bool AcousticEngine::load_calibration_profile(const CalibrationProfile& profile) {
    if (!calibration_.load_profile(profile)) {
        return false;
    }
    sync_after_calibration_change();
    return true;
}

bool AcousticEngine::rollback_calibration() {
    if (!calibration_.rollback()) {
        return false;
    }
    sync_after_calibration_change();
    return true;
}

bool AcousticEngine::start_mode_b_calibration(const ModeBCalConfig& cfg, uint64_t now_epoch_s) {
    return calibration_.start_mode_b(cfg, now_epoch_s);
}

void AcousticEngine::abort_calibration() {
    calibration_.abort();
}

OptimizerResult AcousticEngine::run_mode_c_calibration(
    const FreqResponsePoint* train_pts,
    size_t                   train_count,
    const FreqResponsePoint* val_pts,
    size_t                   val_count,
    const OptimizerConfig&   opt_cfg,
    uint64_t                 now_epoch_s,
    const char*              note
) {
    OptimizerResult res = calibration_.run_mode_c(
        train_pts, train_count, val_pts, val_count, opt_cfg, now_epoch_s, note
    );
    if (res.success) {
        sync_after_calibration_change();
    }
    return res;
}

void AcousticEngine::configure_self_test(const SelfTestConfig& cfg) {
    self_test_cfg_ = cfg;
    self_test_sample_idx_ = 0;
    prng_state_ = 0x12345678u;
    pink_b0_ = pink_b1_ = pink_b2_ = pink_b3_ = pink_b4_ = pink_b5_ = pink_b6_ = 0.0;
}

void AcousticEngine::generate_self_test_pcm24(int32_t* out_pcm24, size_t count) {
    double target_p_rms = kReferencePressurePa * std::pow(10.0, self_test_cfg_.target_spl_db / 20.0);
    double pa_per_norm = weighting_.pa_per_norm_unit();
    double norm_rms = target_p_rms / std::max(pa_per_norm, 1e-12);
    double norm_peak = norm_rms * math::kSqrt2;

    auto next_white = [&]() -> double {
        // Xorshift32 uniform [-1, 1], summed x3 -> ~unit variance approx Gaussian
        double s = 0.0;
        for (int k = 0; k < 3; ++k) {
            uint32_t x = prng_state_;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            prng_state_ = x;
            s += (static_cast<double>(x) / 2147483648.0) - 1.0;
        }
        return s; // std_dev = 1.0 (sum of 3 Uniform(-1,1) has var = 3 * 1/3 = 1.0!)
    };

    for (size_t i = 0; i < count; ++i) {
        double t = static_cast<double>(self_test_sample_idx_++) / cfg_.sample_rate_hz;
        double x = 0.0;

        switch (self_test_cfg_.signal_type) {
            case SelfTestSignalType::SINE_1KHZ_94DB: {
                double p94 = kReferencePressurePa * std::pow(10.0, 94.0 / 20.0);
                double pk = (p94 / pa_per_norm) * math::kSqrt2;
                x = pk * std::sin(2.0 * math::kPi * 1000.0 * t);
                break;
            }
            case SelfTestSignalType::SINE_CUSTOM:
                x = norm_peak * std::sin(2.0 * math::kPi * self_test_cfg_.frequency_hz * t);
                break;
            case SelfTestSignalType::WHITE_NOISE:
                x = norm_rms * next_white();
                break;
            case SelfTestSignalType::PINK_NOISE: {
                double w = next_white();
                // Paul Kellet refined pink noise filter (approx -3 dB/octave)
                pink_b0_ = 0.99886 * pink_b0_ + w * 0.0555179;
                pink_b1_ = 0.99332 * pink_b1_ + w * 0.0750759;
                pink_b2_ = 0.96900 * pink_b2_ + w * 0.1538520;
                pink_b3_ = 0.86650 * pink_b3_ + w * 0.3104856;
                pink_b4_ = 0.55000 * pink_b4_ + w * 0.5329522;
                pink_b5_ = -0.7616 * pink_b5_ - w * 0.0168980;
                double pink = (pink_b0_ + pink_b1_ + pink_b2_ + pink_b3_ + pink_b4_ + pink_b5_ + pink_b6_ + w * 0.5362) * 0.11;
                pink_b6_ = w * 0.115926;
                x = norm_rms * pink * 2.5;
                break;
            }
            case SelfTestSignalType::MULTITONE: {
                static constexpr double kFreqs[5] = {125.0, 500.0, 1000.0, 4000.0, 8000.0};
                double amp = norm_peak / std::sqrt(5.0);
                for (int k = 0; k < 5; ++k) {
                    x += amp * std::sin(2.0 * math::kPi * kFreqs[k] * t);
                }
                break;
            }
            case SelfTestSignalType::IMPULSE_BURST: {
                double frac = std::fmod(t, 1.0);
                if (frac < self_test_cfg_.burst_duty_cycle) {
                    x = norm_peak * std::sin(2.0 * math::kPi * self_test_cfg_.frequency_hz * t);
                }
                break;
            }
            case SelfTestSignalType::SILENCE:
            case SelfTestSignalType::NONE:
            default:
                x = 0.0;
                break;
        }

        double scaled = std::max(-1.0, std::min(0.99999988, x)) * kPcm24FullScalePeak;
        out_pcm24[i] = static_cast<int32_t>(std::llround(scaled));
    }
}

const MeasurementRecord& AcousticEngine::process_self_test_block(size_t sample_count, uint64_t timestamp_us) {
    size_t n = std::min(sample_count, kBlockSizeSamples);
    generate_self_test_pcm24(buf_selftest_, n);
    AudioBlockMeta meta{};
    meta.sequence_number = record_.sequence_number + 1;
    meta.timestamp_us = timestamp_us;
    meta.sample_rate_hz = static_cast<uint32_t>(cfg_.sample_rate_hz);
    meta.sample_count = n;
    meta.dropped_samples_total = prev_dropped_total_;
    meta.dma_overruns_total = prev_overruns_total_;
    meta.gap_before_block = false;
    meta.time_synchronized = false;
    meta.self_test_mode = true;
    return process_block(buf_selftest_, meta, 0, -1);
}

uint32_t AcousticEngine::evaluate_quality_flags(
    const AudioBlockMeta& meta,
    uint64_t              epoch_ms,
    bool                  settling,
    bool                  clipped_this_block
) const {
    uint32_t flags = QF_NONE;
    const CalibrationProfile& prof = calibration_.active_profile();

    if (prof.mode == CalibrationMode::MODE_A_FACTORY_ESTIMATE) {
        flags |= QF_UNCALIBRATED | QF_FACTORY_ESTIMATE;
    }
    if (calibration_.is_profile_expired(epoch_ms / 1000ULL)) {
        flags |= QF_PROFILE_EXPIRED;
    }
    if (profile_mismatch_) {
        flags |= QF_PROFILE_MISMATCH;
    }
    if (!meta.time_synchronized || epoch_ms == 0) {
        flags |= QF_TIME_UNSYNCHRONIZED;
    }
    const IntervalLeq& prim = record_.intervals[static_cast<size_t>(cfg_.primary_interval)];
    if (!prim.complete) {
        flags |= QF_INSUFFICIENT_DURATION;
    }
    if (prim.valid && prim.coverage_ratio < 0.95) {
        flags |= QF_INSUFFICIENT_COVERAGE;
    }
    if (meta.dropped_samples_total > 0 || meta.gap_before_block) {
        flags |= QF_SAMPLE_LOSS;
    }
    if (meta.dma_overruns_total > 0) {
        flags |= QF_DMA_OVERRUN;
    }
    if (clipped_this_block || total_clipped_samples_ > 0) {
        flags |= QF_DIGITAL_CLIPPING;
    }
    if (std::isfinite(record_.time_weighting.lc_peak_db) &&
        record_.time_weighting.lc_peak_db >= (kInmp441MaxAopDbSpl - 3.0)) {
        flags |= QF_ACOUSTIC_OVERLOAD_RISK;
    }
    if (record_.noise_floor.below_validated_range) {
        flags |= QF_BELOW_VALIDATED_RANGE;
    }
    if (std::isfinite(record_.laeq_primary_db) &&
        record_.laeq_primary_db > prof.validated_max_spl_db) {
        flags |= QF_ABOVE_VALIDATED_RANGE;
    }
    // Extended 1/3-octave bands (20-50 Hz & 10-20 kHz) are outside INMP441 validated 63 Hz-8 kHz range
    if (record_.octave.valid) {
        uint8_t dom = record_.octave.dominant_band_index;
        if (dom < kOctaveValidatedMinIdx || dom > kOctaveValidatedMaxIdx) {
            flags |= QF_FREQUENCY_RANGE_UNVALIDATED;
        }
    }
    if (settling) {
        flags |= QF_FILTER_SETTLING;
    }
    if (reference_unavailable_ || prof.mode == CalibrationMode::MODE_A_FACTORY_ESTIMATE) {
        flags |= QF_REFERENCE_UNAVAILABLE;
    }
    if (!cfg_.environment_verified) {
        flags |= QF_ENVIRONMENT_UNVERIFIED;
    }
    if (storage_failure_) {
        flags |= QF_STORAGE_FAILURE;
    }

    return flags;
}

const MeasurementRecord& AcousticEngine::process_block(
    const int32_t*        pcm24,
    const AudioBlockMeta& meta,
    uint64_t              epoch_ms,
    int                   local_hour_0_23
) {
    auto t_start = std::chrono::steady_clock::now();

    if (!pcm24 || meta.sample_count == 0) {
        return record_;
    }

    uint64_t dropped_delta = (meta.dropped_samples_total >= prev_dropped_total_)
                                 ? (meta.dropped_samples_total - prev_dropped_total_)
                                 : 0;
    prev_dropped_total_ = meta.dropped_samples_total;
    prev_overruns_total_ = meta.dma_overruns_total;

    // Feed active Mode B calibration wizard if running
    if (calibration_.state() == CalWizardState::MODE_B_ACQUIRING ||
        calibration_.state() == CalWizardState::MODE_B_VALIDATING) {
        bool finished = calibration_.feed_mode_b_pcm24(
            pcm24, meta.sample_count, dropped_delta, epoch_ms / 1000ULL
        );
        if (finished && calibration_.mode_b_diagnostics().accepted) {
            sync_after_calibration_change();
        }
    }

    // Process in chunks <= kBlockSizeSamples (zero heap allocation)
    size_t offset = 0;
    bool clipped_this_block = false;
    bool settling = weighting_.is_settling();

    while (offset < meta.sample_count) {
        size_t n = std::min(meta.sample_count - offset, kBlockSizeSamples);
        uint64_t chunk_dropped = (offset == 0) ? dropped_delta : 0;
        bool chunk_gap = (offset == 0) && meta.gap_before_block;

        // 1. Signal conditioning (double 3 Hz DC blocker + single gain + ESP-DSP float32 comp & A/C/Z)
        uint64_t clips = 0;
        double dc_mean = 0.0;
        weighting_.process_pcm24_block_f32(
            pcm24 + offset, n,
            buf_pz_, buf_pa_, buf_pc_, buf_raw_norm_,
            &clips, &dc_mean
        );
        total_clipped_samples_ += clips;
        if (clips > 0) clipped_this_block = true;
        last_dc_mean_norm_ = dc_mean;
        settling = weighting_.is_settling();

        // Track 1s raw dBFS RMS & Peak (float32 inner loop -> double 1s accumulator)
        float blk_sq = 0.0f;
        float blk_pk = 0.0f;
        for (size_t i = 0; i < n; ++i) {
            float r = buf_raw_norm_[i];
            blk_sq += r * r;
            float ar = std::fabs(r);
            if (ar > blk_pk) blk_pk = ar;
        }
        dbfs_sq_acc_ += static_cast<double>(blk_sq);
        if (static_cast<double>(blk_pk) > dbfs_peak_acc_) dbfs_peak_acc_ = static_cast<double>(blk_pk);
        dbfs_samps_acc_ += n;
        if (dbfs_samps_acc_ >= static_cast<uint64_t>(cfg_.sample_rate_hz)) {
            last_dbfs_rms_1s_ = math::norm_rms_to_dbfs_aes17(
                std::sqrt(dbfs_sq_acc_ / static_cast<double>(dbfs_samps_acc_))
            );
            last_dbfs_peak_1s_ = math::norm_peak_to_dbfs(dbfs_peak_acc_);
            dbfs_sq_acc_ = 0.0;
            dbfs_peak_acc_ = 0.0;
            dbfs_samps_acc_ = 0;
        }

        // 2. Time weighting (Fast 125 ms / Slow 1 s) & LCpeak / LZpeak (hardware float32)
        time_weighting_.process_block_f32(buf_pz_, buf_pa_, buf_pc_, n, settling);

        // 3. Double-precision Leq / LAE / Lden multi-interval integrators (float32 block sum -> double)
        exposure_.process_block_f32(buf_pz_, buf_pa_, buf_pc_, n, chunk_dropped, settling, local_hour_0_23);

        // 4. 31-band multirate 1/3-octave analyzer (ESP-DSP dsps_biquad_f32 -> double Leq sums)
        octave_.process_block_f32(buf_pz_, n, settling);

        // 5. Narrowband FFT + shared spectral features (ESP-DSP dsps_fft2r_fc32 + float32 bin analysis)
        fft_.push_block_f32(buf_pz_, buf_raw_norm_, n, weighting_.pa_per_norm_unit());

        // 6. Peak-preserving waveform capture (float32)
        waveform_.push_block_f32(buf_raw_norm_, buf_pz_, buf_pa_, buf_pc_, n, clips > 0, chunk_gap);

        // 7. Statistical acoustics (~100 ms cadence), noise floor & event detector
        double dt = static_cast<double>(n) / cfg_.sample_rate_hz;
        if (!settling) {
            double laf = time_weighting_.current_laf_db();
            double lzf = time_weighting_.snapshot().lzf_db;
            stat_accum_dt_ += dt;
            if (stat_accum_dt_ >= 0.095) {
                statistics_.push_sample(laf, stat_accum_dt_);
                stat_accum_dt_ = 0.0;
            }
            noise_floor_.update(laf, lzf, dt);

            IntervalLeq int1s = exposure_.interval_snapshot(IntervalId::INT_1S);
            NoiseFloorSnapshot nf = noise_floor_.snapshot(laf);
            event_detector_.update(
                meta.timestamp_us,
                dt,
                laf,
                int1s.lceq_db,
                time_weighting_.current_lc_peak_block_db(),
                nf.estimated_floor_dba,
                fft_.descriptors().valid ? static_cast<double>(fft_.descriptors().dominant_freq_hz) : NAN
            );
        }

        total_samples_processed_ += n;
        offset += n;
    }

    // Assemble unified MeasurementRecord (single source of truth)
    record_.sequence_number = meta.sequence_number;
    record_.timestamp_us = meta.timestamp_us;
    record_.epoch_ms = epoch_ms;
    record_.calibration_mode = calibration_.active_profile().mode;
    record_.calibration_profile_id = calibration_.active_profile().profile_id;
    record_.self_test_active = meta.self_test_mode || self_test_active();
    record_.primary_interval = cfg_.primary_interval;
    record_.integration_mode = cfg_.integration_mode;

    for (size_t i = 0; i < static_cast<size_t>(IntervalId::INT_COUNT); ++i) {
        record_.intervals[i] = exposure_.interval_snapshot(static_cast<IntervalId>(i), cfg_.integration_mode);
    }

    const IntervalLeq& prim = record_.intervals[static_cast<size_t>(cfg_.primary_interval)];
    const IntervalLeq& int1s = record_.intervals[static_cast<size_t>(IntervalId::INT_1S)];
    record_.laeq_primary_db = prim.laeq_db;
    record_.lzeq_primary_db = prim.lzeq_db;
    record_.lceq_primary_db = prim.lceq_db;

    record_.time_weighting = time_weighting_.snapshot(int1s.laeq_db, int1s.lceq_db);
    record_.octave = octave_.snapshot(int1s.lzeq_db);
    record_.fft_summary = fft_.snapshot();
    record_.statistics = statistics_.snapshot();
    record_.exposure = exposure_.environmental_snapshot();
    record_.noise_floor = noise_floor_.snapshot(record_.time_weighting.laf_db);
    record_.tonal = tonal_.analyze(
        record_.octave,
        record_.fft_summary,
        fft_.descriptors().valid ? static_cast<double>(fft_.descriptors().harmonic_ratio) : 0.0
    );

    const CalibrationProfile& prof = calibration_.active_profile();
    record_.uncertainty = uncertainty_.evaluate(prof.validation_1khz_error_db);

    // Populate shared AcousticFeatures struct for edge-ai
    AcousticFeatures& feat = record_.features;
    feat.timestamp_us = meta.timestamp_us;
    feat.valid = int1s.valid && record_.octave.valid;
    feat.laeq_1s_db = int1s.laeq_db;
    feat.lzeq_1s_db = int1s.lzeq_db;
    feat.lceq_1s_db = int1s.lceq_db;
    feat.lc_minus_la_db = (std::isfinite(int1s.lceq_db) && std::isfinite(int1s.laeq_db))
                              ? (int1s.lceq_db - int1s.laeq_db)
                              : NAN;
    feat.laf_db = record_.time_weighting.laf_db;
    feat.lc_peak_db = record_.time_weighting.lc_peak_db;
    feat.crest_factor_db = record_.time_weighting.crest_factor_c_db;
    feat.noise_floor_dba = record_.noise_floor.estimated_floor_dba;
    feat.snr_above_floor_db = record_.noise_floor.current_snr_db;
    for (size_t b = 0; b < kOctaveBandCount; ++b) {
        double v = record_.octave.leq_1s_z_db[b];
        feat.octave_bands_db[b] = static_cast<float>(v);
        feat.octave_bands_valid[b] = std::isfinite(v);
    }
    const SpectralDescriptors& sd = fft_.descriptors();
    feat.spectral_centroid_hz = sd.centroid_hz;
    feat.spectral_bandwidth_hz = sd.bandwidth_hz;
    feat.spectral_rolloff_85_hz = sd.rolloff_85_hz;
    feat.spectral_flatness = sd.flatness;
    feat.spectral_flux = sd.flux;
    feat.spectral_entropy = sd.entropy;
    feat.zero_crossing_rate = sd.zero_crossing_rate_hz;
    feat.dominant_freq_hz = sd.dominant_freq_hz;
    feat.tonal_prominence_db = static_cast<float>(record_.tonal.prominence_db);
    feat.harmonic_ratio = sd.harmonic_ratio;
    feat.temporal_modulation_db =
        (std::isfinite(record_.time_weighting.laf_max_db) && std::isfinite(record_.time_weighting.laf_min_db))
            ? static_cast<float>(record_.time_weighting.laf_max_db - record_.time_weighting.laf_min_db)
            : 0.0f;
    feat.harmonic_count = record_.tonal.harmonic_count;
    feat.tonal_detected = record_.tonal.tonal_detected;
    feat.impulsive_detected = event_detector_.is_impulsive_now();

    // Integrity & execution timing
    record_.samples_processed = total_samples_processed_;
    record_.samples_dropped = meta.dropped_samples_total;
    record_.clipped_samples = total_clipped_samples_;
    record_.dbfs_rms_1s = last_dbfs_rms_1s_;
    record_.dbfs_peak_1s = last_dbfs_peak_1s_;
    record_.dc_offset_norm = last_dc_mean_norm_;
    record_.quality_flags = evaluate_quality_flags(meta, epoch_ms, settling, clipped_this_block);

    auto t_end = std::chrono::steady_clock::now();
    record_.dsp_exec_time_us =
        static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(t_end - t_start).count()) * 1e-3;

    return record_;
}

} // namespace suara
