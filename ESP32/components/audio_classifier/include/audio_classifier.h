#pragma once

#include <cstddef>
#include <cstdint>

namespace suara {

constexpr std::size_t kAudioNumClasses = 12;
constexpr std::size_t kAudioNumOctaveBands = 31;
constexpr std::size_t kAudioNumFeatures = 24;

enum class AudioClass : uint8_t {
    MOTORCYCLE = 0,
    CAR = 1,
    HEAVY_VEHICLE = 2,
    VEHICLE_HORN = 3,
    SIREN = 4,
    HUMAN_SPEECH = 5,
    CONSTRUCTION = 6,
    MACHINERY = 7,
    RAIN = 8,
    WIND = 9,
    BACKGROUND_NOISE = 10,
    UNKNOWN = 11
};

enum class AudioModelStatus : uint8_t {
    MODEL_NOT_INSTALLED = 0,
    SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED = 1,
    FIELD_TRAINED_PROVISIONAL = 2,
    FIELD_VALIDATED = 3
};

enum class AudioClassifierBackend : uint8_t {
    RANDOM_FOREST_NATIVE = 0,
    RULE_BASED_DIAGNOSTIC = 1,
    DISABLED = 2
};

inline const char* audio_class_name(AudioClass c) noexcept {
    switch (c) {
        case AudioClass::MOTORCYCLE: return "motorcycle";
        case AudioClass::CAR: return "car";
        case AudioClass::HEAVY_VEHICLE: return "heavy_vehicle";
        case AudioClass::VEHICLE_HORN: return "vehicle_horn";
        case AudioClass::SIREN: return "siren";
        case AudioClass::HUMAN_SPEECH: return "human_speech";
        case AudioClass::CONSTRUCTION: return "construction";
        case AudioClass::MACHINERY: return "machinery";
        case AudioClass::RAIN: return "rain";
        case AudioClass::WIND: return "wind";
        case AudioClass::BACKGROUND_NOISE: return "background_noise";
        case AudioClass::UNKNOWN:
        default: return "unknown";
    }
}

inline const char* audio_model_status_name(AudioModelStatus s) noexcept {
    switch (s) {
        case AudioModelStatus::MODEL_NOT_INSTALLED: return "MODEL_NOT_INSTALLED";
        case AudioModelStatus::SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED: return "SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED";
        case AudioModelStatus::FIELD_TRAINED_PROVISIONAL: return "FIELD_TRAINED_PROVISIONAL";
        case AudioModelStatus::FIELD_VALIDATED: return "FIELD_VALIDATED";
        default: return "MODEL_NOT_INSTALLED";
    }
}

// Shared acoustic features produced by dsp-core (SLM 31-band + FFT + broadband).
// Read-only input to AI: classifier NEVER modifies metrology samples or SPL values.
struct AudioFeatureInput {
    uint64_t timestamp_us = 0;
    bool valid = false;
    uint32_t quality_flags = 0;

    // Broadband acoustic metrics (read-only context, never mutated)
    float laeq_1s = 0.0f;
    float lzeq_1s = 0.0f;
    float lceq_1s = 0.0f;
    float laf_max = 0.0f;
    float lc_peak = 0.0f;

    // 31-band 1/3-octave Z-weighted band levels (20 Hz .. 20 kHz, index 0..30)
    float band_db[kAudioNumOctaveBands] = {};
    bool band_valid[kAudioNumOctaveBands] = {};

    // Shared FFT spectral descriptors (computed once by fft_analyzer)
    float spectral_centroid_hz = 0.0f;
    float spectral_bandwidth_hz = 0.0f;
    float spectral_rolloff85_hz = 0.0f;
    float spectral_flatness = 0.0f;      // [0, 1]
    float spectral_flux = 0.0f;          // >= 0
    float spectral_entropy = 0.0f;       // [0, 1]
    float dominant_freq_hz = 0.0f;
    float tonal_prominence_db = 0.0f;
    float harmonic_ratio = 0.0f;         // [0, 1]

    // Temporal / envelope descriptors
    float crest_factor_db = 0.0f;        // LCpeak - LCeq (or waveform crest)
    float lf_ratio_db = 0.0f;            // LCeq - LAeq
    float temporal_modulation_db = 0.0f; // Fast-envelope variation / std (dB)
    float zero_crossing_rate_hz = 0.0f;
};

// Compact Flash-resident decision tree node (12 bytes) for native RF inference.
struct AudioRfNode {
    int16_t feature_idx;  // >= 0: split feature index; -1: leaf node
    int16_t left_child;   // child node index inside tree's node slice
    int16_t right_child;  // child node index inside tree's node slice
    int16_t leaf_idx;     // index into leaf_probs table when feature_idx < 0
    float threshold;      // split threshold (<= goes left, > goes right)
};

struct AudioRfTreeSlice {
    uint32_t node_offset;
    uint16_t node_count;
    uint16_t max_depth;
};

struct AudioRfModelDescriptor {
    const char* model_id;
    const char* version;
    AudioModelStatus provenance;
    uint16_t num_trees;
    uint16_t num_features;
    uint16_t num_classes;
    uint32_t total_nodes;
    uint32_t total_leaves;
    const AudioRfTreeSlice* trees;
    const AudioRfNode* nodes;
    // Quantized Q8 leaf class probabilities: leaf_probs[leaf_idx * num_classes + c] in [0..255]
    const uint8_t* leaf_probs_q8;
    const float* feature_mean;
    const float* feature_scale;
    uint32_t flash_bytes;
};

struct AudioClassScore {
    AudioClass label = AudioClass::UNKNOWN;
    float probability = 0.0f;
};

struct AudioClassifierConfig {
    AudioClassifierBackend backend = AudioClassifierBackend::RANDOM_FOREST_NATIVE;
    float confidence_threshold = 0.42f;     // Below this -> predicted_class = UNKNOWN
    float ambiguity_margin = 0.12f;         // top1 - top2 < margin -> ambiguous = true
    float multilabel_threshold = 0.25f;     // Secondary classes above this set active_classes_mask
    float smoothing_alpha = 0.35f;          // Exponential temporal smoothing [0.05..1.0]
    float min_valid_laeq_db = 20.0f;        // Below sensor floor -> low signal / background
    bool enable_temporal_smoothing = true;
};

struct AudioClassificationResult {
    uint64_t timestamp_us = 0;
    bool valid = false;
    AudioModelStatus model_status = AudioModelStatus::MODEL_NOT_INSTALLED;
    AudioClassifierBackend backend_used = AudioClassifierBackend::DISABLED;
    AudioClass predicted_class = AudioClass::UNKNOWN;
    float confidence = 0.0f;
    float raw_confidence = 0.0f;
    bool low_confidence = true;
    bool ambiguous = false;
    uint16_t active_classes_mask = 0;       // Bitmask of classes >= multilabel_threshold
    AudioClassScore top3[3] = {};
    float class_probs[kAudioNumClasses] = {};
    uint32_t inference_time_us = 0;
    uint32_t quality_flags_passthrough = 0;
    bool per_class_spl_estimated = false;   // Always false: AI never estimates per-source dBA SPL
};

class AudioClassifier {
public:
    AudioClassifier() noexcept;

    // Load compiled model descriptor (pass nullptr to explicitly unload -> MODEL_NOT_INSTALLED)
    void set_model(const AudioRfModelDescriptor* model) noexcept;
    void load_default_prototype_model() noexcept;
    const AudioRfModelDescriptor* model() const noexcept { return model_; }

    void set_config(const AudioClassifierConfig& cfg) noexcept;
    const AudioClassifierConfig& config() const noexcept { return config_; }

    void reset_smoothing() noexcept;

    // Extract level-invariant 24-dim feature vector from shared SLM/FFT inputs.
    // Returns false if input is invalid or non-finite.
    static bool extract_features(const AudioFeatureInput& input,
                                 float out_features[kAudioNumFeatures]) noexcept;

    // Run deterministic native C++ inference (zero heap allocation).
    AudioClassificationResult classify(const AudioFeatureInput& input) noexcept;

    // Memory accounting for Resource Monitor & reports.
    std::size_t model_flash_bytes() const noexcept;
    std::size_t runtime_sram_bytes() const noexcept { return sizeof(*this); }

private:
    void run_rf_inference(const float features[kAudioNumFeatures],
                          float out_probs[kAudioNumClasses]) const noexcept;
    void run_rule_inference(const AudioFeatureInput& input,
                            const float features[kAudioNumFeatures],
                            float out_probs[kAudioNumClasses]) const noexcept;

    const AudioRfModelDescriptor* model_ = nullptr;
    AudioClassifierConfig config_{};
    float smoothed_probs_[kAudioNumClasses] = {};
    bool smoothing_initialized_ = false;
};

// Built-in compact prototype model accessor (defined in ESP32/models/audio/suara_audio_rf_model.h)
const AudioRfModelDescriptor* suara_get_default_audio_rf_model() noexcept;

}  // namespace suara
