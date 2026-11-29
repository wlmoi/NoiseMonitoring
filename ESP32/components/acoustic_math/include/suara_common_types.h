#ifndef SUARA_COMMON_TYPES_H
#define SUARA_COMMON_TYPES_H

#include <cstdint>
#include <cstddef>
#include <cmath>

namespace suara {

// ============================================================================
// Core Metrology & Audio Acquisition Constants
// ============================================================================
static constexpr uint32_t kSampleRateHz           = 48000;
static constexpr size_t   kBlockSizeSamples       = 512;
static constexpr double   kBlockDurationSec       = static_cast<double>(kBlockSizeSamples) / static_cast<double>(kSampleRateHz);
static constexpr double   kReferencePressurePa    = 20.0e-6;            // p0 = 20 uPa
static constexpr double   kReferencePressureSq    = 4.0e-10;            // p0^2 = 4e-10 Pa^2
static constexpr double   kPcm24FullScalePeak     = 8388608.0;          // 2^23
static constexpr double   kPcm24FullScaleRms      = 8388608.0 / 1.4142135623730950488; // 2^23 / sqrt(2)

// Nominal INMP441 sensitivity: -26 dBFS RMS at 94 dB SPL (1.0 Pa RMS, 1 kHz)
static constexpr double   kInmp441NominalSensDbfs = -26.0;              // dBFS at 1 Pa RMS
static constexpr double   kInmp441NominalRefSpl   = 94.0;               // dB SPL
static constexpr double   kInmp441NominalEinDba   = 33.0;               // ~33 dBA EIN (61 dBA SNR)
static constexpr double   kInmp441MaxAopDbSpl     = 120.0;              // 120 dB SPL AOP

static constexpr size_t   kOctaveBandCount        = 31;                 // 20 Hz .. 20 kHz (1/3 octave)
static constexpr size_t   kOctaveValidatedMinIdx  = 5;                  // 63 Hz
static constexpr size_t   kOctaveValidatedMaxIdx  = 26;                 // 8000 Hz
static constexpr size_t   kMaxCompSosSections     = 8;
static constexpr size_t   kMaxFftSize             = 8192;
static constexpr size_t   kDefaultFftSize         = 4096;
static constexpr size_t   kWaveformMaxPoints      = 512;
static constexpr size_t   kMaxFftPeaks            = 8;
static constexpr size_t   kMaxHarmonics           = 8;
static constexpr size_t   kMaxEventHistory        = 32;
static constexpr size_t   kMaxUncertaintyTerms    = 16;

// ============================================================================
// Quality Flags Bitmask (18 mandatory metrology & integrity flags)
// ============================================================================
enum QualityFlagBits : uint32_t {
    QF_NONE                        = 0u,
    QF_UNCALIBRATED                = (1u << 0),
    QF_FACTORY_ESTIMATE            = (1u << 1),
    QF_PROFILE_EXPIRED             = (1u << 2),
    QF_PROFILE_MISMATCH            = (1u << 3),
    QF_TIME_UNSYNCHRONIZED         = (1u << 4),
    QF_INSUFFICIENT_DURATION       = (1u << 5),
    QF_INSUFFICIENT_COVERAGE       = (1u << 6),
    QF_SAMPLE_LOSS                 = (1u << 7),
    QF_DMA_OVERRUN                 = (1u << 8),
    QF_DIGITAL_CLIPPING            = (1u << 9),
    QF_ACOUSTIC_OVERLOAD_RISK      = (1u << 10),
    QF_BELOW_VALIDATED_RANGE       = (1u << 11),
    QF_ABOVE_VALIDATED_RANGE       = (1u << 12),
    QF_FREQUENCY_RANGE_UNVALIDATED = (1u << 13),
    QF_FILTER_SETTLING             = (1u << 14),
    QF_REFERENCE_UNAVAILABLE       = (1u << 15),
    QF_ENVIRONMENT_UNVERIFIED      = (1u << 16),
    QF_STORAGE_FAILURE             = (1u << 17)
};

// ============================================================================
// Operating, Calibration, Weighting & Signal Enums
// ============================================================================
enum class WeightingType : uint8_t {
    Z = 0,
    A = 1,
    C = 2
};

enum class TimeWeightingType : uint8_t {
    FAST = 0, // tau = 125 ms
    SLOW = 1  // tau = 1000 ms
};

enum class IntervalId : uint8_t {
    INT_1S = 0,
    INT_10S = 1,
    INT_60S = 2,
    INT_15M = 3,
    INT_1H = 4,
    INT_SESSION = 5,
    INT_COUNT = 6
};

enum class IntegrationMode : uint8_t {
    ROLLING = 0,
    FIXED   = 1
};

enum class CalibrationMode : uint8_t {
    MODE_A_FACTORY_ESTIMATE = 0,
    MODE_B_SINGLE_POINT_1KHZ = 1,
    MODE_C_FREQUENCY_RESPONSE_EQ = 2
};

enum class WaveformTap : uint8_t {
    RAW_PCM = 0,
    CALIBRATED_PA = 1,
    A_WEIGHTED = 2,
    C_WEIGHTED = 3
};

enum class SelfTestSignalType : uint8_t {
    NONE = 0,
    SINE_1KHZ_94DB = 1,
    SINE_CUSTOM = 2,
    WHITE_NOISE = 3,
    PINK_NOISE = 4,
    MULTITONE = 5,
    IMPULSE_BURST = 6,
    SILENCE = 7
};

enum class GuardBandStatus : uint8_t {
    UNAVAILABLE = 0,
    PASS_CATEGORY_B_3DB = 1,      // |error| + U <= 3.0 dB
    INDETERMINATE_GUARD_BAND = 2, // |error| <= 3.0 dB but |error| + U > 3.0 dB
    FAIL_CATEGORY_B_3DB = 3       // |error| > 3.0 dB
};

// ============================================================================
// Biquad SOS Section (Direct Form II Transposed / ESP-DSP compatible)
// Transfer function: H(z) = (b0 + b1*z^-1 + b2*z^-2) / (1 + a1*z^-1 + a2*z^-2)
// ============================================================================
struct BiquadCoeffs {
    double b0;
    double b1;
    double b2;
    double a1;
    double a2;
};

struct BiquadState {
    double z1;
    double z2;
};

// ============================================================================
// Calibration Profile (versioned, CRC32-protected, rollback-capable)
// ============================================================================
struct CalibrationProfile {
    uint32_t        schema_version;          // e.g., 1
    uint32_t        profile_id;
    uint32_t        revision;
    CalibrationMode mode;
    uint64_t        created_epoch_s;
    uint64_t        valid_until_epoch_s;     // 0 = unscheduled expiry
    char            mic_id[32];
    char            calibrator_model[32];
    char            calibrator_serial[32];
    char            operator_note[64];

    // Primary linear sensitivity: Pa per full-scale-peak-normalized unit (x_norm = pcm24 / 2^23)
    // For nominal INMP441 (-26 dBFS RMS at 1 Pa RMS):
    //   x_norm_rms_at_1Pa = 10^(-26/20) / sqrt(2)
    //   pa_per_fs_peak    = 1.0 / x_norm_rms_at_1Pa = sqrt(2) * 10^(26/20) = 28.21737... Pa/unit
    double          sensitivity_dbfs_at_94db;  // e.g. -26.0 dBFS
    double          reference_spl_db;          // e.g. 94.0 dB SPL
    double          pa_per_norm_unit;          // Single sensitivity gain applied ONCE
    double          level_offset_db;           // Diagnostic delta from nominal (-26 dBFS)

    // Optional bounded SOS frequency-response compensation filter (Mode C only)
    uint8_t         comp_sos_count;            // 0..kMaxCompSosSections
    bool            comp_enabled;
    BiquadCoeffs    comp_sos[kMaxCompSosSections];
    double          comp_max_pole_radius;
    double          comp_max_gain_db;

    // Independent validation summary
    bool            validation_passed;
    double          validation_1khz_error_db;
    double          validation_max_band_error_db;
    double          validation_rms_band_error_db;
    double          drift_from_previous_db;

    // Validated acoustic operating range
    double          validated_min_spl_db;      // e.g. 40.0 dBA (above ~33 dBA EIN + margin)
    double          validated_max_spl_db;      // e.g. 115.0 dB SPL (below 120 dB AOP)
    double          validated_min_freq_hz;     // e.g. 63.0 Hz
    double          validated_max_freq_hz;     // e.g. 8000.0 Hz

    uint32_t        crc32;
};

// ============================================================================
// Uncertainty Budget (GUM JCGM 100 Type A + Type B)
// ============================================================================
enum class UncertaintyType : uint8_t {
    TYPE_A_REPEATABILITY = 0,
    TYPE_B_RECTANGULAR = 1,
    TYPE_B_NORMAL = 2,
    TYPE_B_TRIANGULAR = 3
};

struct UncertaintyContributor {
    char            name[32];
    UncertaintyType type;
    double          standard_uncertainty_db; // u_i (NAN if unknown)
    double          sensitivity_coeff;       // c_i (typically 1.0)
    bool            known;                   // false => never silently zeroed!
};

struct UncertaintySummary {
    bool                   complete;             // false if any contributor is unknown
    size_t                 contributor_count;
    UncertaintyContributor contributors[kMaxUncertaintyTerms];
    double                 correlation_term_sq;  // 2 * sum r_ij c_i u_i c_j u_j
    double                 combined_u_c_db;      // sqrt(sum (c_i u_i)^2 + corr)
    double                 coverage_factor_k;    // k = 2.0 (~95% confidence)
    double                 expanded_u_db;        // U = k * u_c (NAN if incomplete/unavailable)
    double                 measured_error_db;    // |error| when reference exists
    GuardBandStatus        guard_band_status;    // Category B (|error|+U <= 3 dB), NOT Class 1!
};

// ============================================================================
// Interval Leq Snapshot (Fixed or Rolling)
// ============================================================================
struct IntervalLeq {
    IntervalId      id;
    IntegrationMode mode;
    double          target_duration_s;
    double          elapsed_s;
    uint64_t        valid_samples;
    uint64_t        expected_samples;
    double          coverage_ratio;    // valid_samples / expected_samples
    double          laeq_db;           // NAN when invalid
    double          lzeq_db;           // NAN when invalid
    double          lceq_db;           // NAN when invalid
    double          lae_db;            // Sound Exposure Level over interval
    bool            complete;          // elapsed >= target_duration_s
    bool            valid;
};

// ============================================================================
// Time Weighting & Peak Snapshot
// ============================================================================
struct TimeWeightingSnapshot {
    double laf_db;
    double las_db;
    double lcf_db;
    double lcs_db;
    double lzf_db;
    double lzs_db;
    double laf_max_db;
    double laf_min_db;
    double las_max_db;
    double las_min_db;
    double lc_peak_db;           // Sample-domain C-weighted peak (see intersample note)
    double lz_peak_db;           // Sample-domain Z-weighted peak
    double crest_factor_a_db;    // LAFmax/peak proxy or sample peak - LAeq
    double crest_factor_c_db;    // LCpeak - LCeq_1s
    bool   valid;
};

// ============================================================================
// 31-Band 1/3-Octave Spectrum Snapshot + Verification Registry
// ============================================================================
struct OctaveBandInfo {
    uint8_t index;               // 0..30
    int8_t  k_index;             // -17..+13 relative to 1 kHz
    double  nominal_hz;          // IEC nominal label (20, 25, ..., 20000)
    double  exact_fc_hz;         // 1000 * 10^(3*k/30)
    double  exact_f1_hz;         // fc * G^(-1/6)
    double  exact_f2_hz;         // fc * G^(+1/6)
    uint8_t decimation_stage;    // 0 (48k), 1 (24k), ..., 6 (750 Hz)
    double  stage_fs_hz;
    bool    validated_hw_range;  // true for 63 Hz .. 8 kHz (INMP441 validated band)
    double  max_passband_err_db; // Analytical digital error at fc/edges
    double  min_stopband_att_db; // Verified attenuation at +/-1 octave / Nyquist
    bool    design_verified;
};

struct OctaveSpectrumSnapshot {
    double leq_1s_z_db[kOctaveBandCount];
    double leq_60s_z_db[kOctaveBandCount];
    double leq_session_z_db[kOctaveBandCount];
    double max_hold_z_db[kOctaveBandCount];
    double leq_1s_a_db[kOctaveBandCount];      // Band + IEC A-weighting offset for display
    double leq_1s_c_db[kOctaveBandCount];      // Band + IEC C-weighting offset for display
    double band_sum_z_diagnostic_db;           // Diagnostic ONLY, never primary LZeq!
    double band_sum_a_diagnostic_db;           // Diagnostic ONLY, never primary LAeq!
    double band_sum_c_diagnostic_db;           // Diagnostic ONLY, never primary LCeq!
    double broadband_vs_bandsum_diff_z_db;     // Cross-check residual
    uint8_t dominant_band_index;
    bool    valid;
};

// ============================================================================
// FFT Spectrum Snapshot & Shared Spectral Feature Vector (for edge-ai!)
// ============================================================================
struct FftPeak {
    double frequency_hz;
    double level_db_spl;
    double level_dbfs;
    double prominence_db;
};

struct AcousticFeatures {
    // Shared between dsp-core (fft_analyzer + octave_analyzer + time_weighting) and edge-ai!
    uint64_t timestamp_us;
    bool     valid;
    double   laeq_1s_db;
    double   lzeq_1s_db;
    double   lceq_1s_db;
    double   lc_minus_la_db;                   // Low-frequency indicator
    double   laf_db;
    double   lc_peak_db;
    double   crest_factor_db;
    double   noise_floor_dba;
    double   snr_above_floor_db;

    // 31-band 1/3-octave Z-weighted 1s levels (dB SPL, NAN if invalid)
    float    octave_bands_db[kOctaveBandCount];
    bool     octave_bands_valid[kOctaveBandCount];

    // Shared FFT narrowband descriptors
    float    spectral_centroid_hz;
    float    spectral_bandwidth_hz;
    float    spectral_rolloff_85_hz;
    float    spectral_flatness;                // 0..1 (Wiener entropy ratio)
    float    spectral_flux;
    float    spectral_entropy;                 // 0..1 normalized Shannon entropy
    float    zero_crossing_rate;               // crossings/sec (Hz)
    float    dominant_freq_hz;
    float    tonal_prominence_db;
    float    harmonic_ratio;                   // 0..1 harmonic energy ratio
    float    temporal_modulation_db;           // LAFmax - LAFmin or envelope variation
    uint8_t  harmonic_count;
    bool     tonal_detected;
    bool     impulsive_detected;
};

struct FftSnapshot {
    uint16_t fft_size;                         // 1024/2048/4096/8192
    uint16_t bin_count;                        // fft_size/2 + 1
    double   bin_width_hz;
    double   coherent_gain;                    // 0.5 for Hann
    double   enbw_bins;                        // 1.5 for Hann
    double   enbw_hz;
    FftPeak  peaks[kMaxFftPeaks];
    uint8_t  peak_count;
    double   fundamental_hz;
    double   thd_percent;
    uint8_t  harmonic_count;
    bool     valid;
    // Magnitude arrays are accessed via FftAnalyzer pointers to keep MeasurementRecord compact
};

// ============================================================================
// Statistical Acoustics, Exposure, Events, Tonal & Noise Floor Snapshots
// ============================================================================
struct StatisticalSnapshot {
    double   la10_db;
    double   la50_db;
    double   la90_db;
    double   la95_db;
    double   mean_db;
    double   std_dev_db;
    uint32_t sample_count;
    double   duration_s;
    bool     sufficient_duration;
    bool     valid;
};

struct EnvironmentalExposureSnapshot {
    double lday_db;
    double levening_db;
    double lnight_db;
    double lden_db;
    double day_coverage_ratio;
    double evening_coverage_ratio;
    double night_coverage_ratio;
    double lf_indicator_db;                    // LCeq - LAeq (60s)
    bool   lden_valid;
};

enum class AcousticEventType : uint8_t {
    THRESHOLD_EXCEEDANCE = 0,
    IMPULSIVE_TRANSIENT = 1,
    TONAL_EVENT = 2,
    LOW_FREQUENCY_EVENT = 3
};

struct AcousticEvent {
    uint32_t          event_id;
    AcousticEventType type;
    uint64_t          start_time_us;
    uint64_t          end_time_us;
    double            duration_s;
    double            peak_laf_db;
    double            peak_lc_db;
    double            event_lae_db;
    double            dominant_freq_hz;
    bool              active;
};

struct NoiseFloorSnapshot {
    double estimated_floor_dba;
    double estimated_floor_dbz;
    double current_snr_db;
    bool   below_validated_range;
    bool   valid;
};

struct TonalSnapshot {
    bool    tonal_detected;
    uint8_t tonal_band_index;
    double  tonal_frequency_hz;
    double  prominence_db;
    uint8_t harmonic_count;
    double  harmonic_ratio;
    bool    valid;
};

// ============================================================================
// Waveform Envelope Point & Snapshot
// ============================================================================
struct WaveformEnvelopePoint {
    float min_val;
    float max_val;
    float rms_val;
    bool  clipped;
    bool  gap;
};

struct WaveformSnapshot {
    WaveformTap           tap;
    double                timebase_ms;         // 10..10000 ms
    uint16_t              point_count;
    WaveformEnvelopePoint points[kWaveformMaxPoints];
    float                 window_rms;
    float                 window_peak;
    bool                  any_clipped;
    bool                  any_gap;
    bool                  frozen;
    bool                  triggered;
};

// ============================================================================
// Audio Block Input & Integrity Metadata
// ============================================================================
struct AudioBlockMeta {
    uint64_t sequence_number;
    uint64_t timestamp_us;
    uint32_t sample_rate_hz;
    size_t   sample_count;
    uint64_t dropped_samples_total;
    uint64_t dma_overruns_total;
    bool     gap_before_block;
    bool     time_synchronized;
    bool     self_test_mode;
};

// ============================================================================
// Single Source of Truth: MeasurementRecord
// Consumed directly by Web UI, MQTT Telemetry (Legacy + v2), Data Logger,
// Terminal CLI, and Edge AI / Sensor Fusion.
// ============================================================================
struct MeasurementRecord {
    uint64_t                      sequence_number;
    uint64_t                      timestamp_us;
    uint64_t                      epoch_ms;              // 0 if time unsynchronized
    uint32_t                      quality_flags;         // QualityFlagBits bitmask
    CalibrationMode               calibration_mode;
    uint32_t                      calibration_profile_id;
    bool                          self_test_active;

    // Primary broadband metrics (default 60s rolling/fixed + all intervals)
    IntervalId                    primary_interval;
    IntegrationMode               integration_mode;
    double                        laeq_primary_db;       // NAN when invalid
    double                        lzeq_primary_db;       // NAN when invalid
    double                        lceq_primary_db;       // NAN when invalid
    IntervalLeq                   intervals[static_cast<size_t>(IntervalId::INT_COUNT)];

    // Time weightings & peaks
    TimeWeightingSnapshot         time_weighting;

    // 31-band 1/3-octave spectrum
    OctaveSpectrumSnapshot        octave;

    // FFT peak/summary metadata
    FftSnapshot                   fft_summary;

    // Statistical, exposure, noise floor, tonal
    StatisticalSnapshot           statistics;
    EnvironmentalExposureSnapshot exposure;
    NoiseFloorSnapshot            noise_floor;
    TonalSnapshot                 tonal;

    // Uncertainty (GUM k=2)
    UncertaintySummary            uncertainty;

    // Shared feature vector for edge-ai
    AcousticFeatures              features;

    // Integrity counters
    uint64_t                      samples_processed;
    uint64_t                      samples_dropped;
    uint64_t                      clipped_samples;
    double                        dbfs_rms_1s;
    double                        dbfs_peak_1s;
    double                        dc_offset_norm;
    double                        dsp_exec_time_us;
};

} // namespace suara

#endif // SUARA_COMMON_TYPES_H
