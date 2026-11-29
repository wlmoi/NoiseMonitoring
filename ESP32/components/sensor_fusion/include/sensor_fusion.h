#pragma once

#include <cstddef>
#include <cstdint>

#include "audio_classifier.h"
#include "object_tracker.h"
#include "vision_classifier.h"

namespace suara {

constexpr std::size_t kFusionHistoryCapacity = 32;
constexpr std::size_t kFusionObsBufferCapacity = 16;

// Explicit association types: NEVER claim spatial localization from a single microphone.
enum class FusionAssociationType : uint8_t {
    TEMPORAL_CORRELATION_ONLY = 0,
    ACOUSTIC_ONLY = 1,
    VISUAL_ONLY = 2,
    UNRESOLVED_OVERLAPPING_SOURCES = 3
};

inline const char* fusion_association_name(FusionAssociationType t) noexcept {
    switch (t) {
        case FusionAssociationType::TEMPORAL_CORRELATION_ONLY: return "TEMPORAL_CORRELATION_ONLY";
        case FusionAssociationType::ACOUSTIC_ONLY: return "ACOUSTIC_ONLY";
        case FusionAssociationType::VISUAL_ONLY: return "VISUAL_ONLY";
        case FusionAssociationType::UNRESOLVED_OVERLAPPING_SOURCES: return "UNRESOLVED_OVERLAPPING_SOURCES";
        default: return "ACOUSTIC_ONLY";
    }
}

// Read-only acoustic observation snapshot (measured SPLs are NEVER altered by fusion)
struct AcousticObservation {
    uint64_t timestamp_us = 0;
    bool valid = false;
    bool is_event_peak = false;
    uint32_t quality_flags = 0;

    float laeq_db = 0.0f;
    float lzeq_db = 0.0f;
    float lceq_db = 0.0f;
    float laf_max_db = 0.0f;
    float lc_peak_db = 0.0f;
    float dominant_freq_hz = 0.0f;
    int8_t dominant_band_idx = -1;

    AudioClass acoustic_class = AudioClass::UNKNOWN;
    float acoustic_confidence = 0.0f;
    bool acoustic_ambiguous = false;
    uint16_t acoustic_active_mask = 0;
};

struct VisualObservation {
    uint64_t timestamp_us = 0;
    bool camera_available = false;
    bool frame_valid = false;
    VisionOperatingMode vision_mode = VisionOperatingMode::DISABLED;
    uint32_t total_active_tracks = 0;
    uint32_t active_by_class[kVisionNumClassesWithUnknown] = {};
    uint32_t new_crossings_by_class[kVisionNumClassesWithUnknown] = {};
    uint32_t total_new_crossings = 0;
};

struct FusedEventRecord {
    uint64_t event_id = 0;
    uint64_t timestamp_us = 0;
    uint64_t acoustic_ts_us = 0;
    uint64_t visual_ts_us = 0;
    int64_t time_delta_us = 0;

    FusionAssociationType association_type = FusionAssociationType::ACOUSTIC_ONLY;
    float temporal_correlation_score = 0.0f;
    bool overlapping_sources_detected = false;

    // Hard scientific guardrails (always false for single-INMP441 + single-OV5640)
    bool spatial_localization_supported = false;
    bool per_source_spl_estimated = false;

    // Verbatim measured metrology (read-only passthrough)
    bool acoustic_valid = false;
    uint32_t acoustic_quality_flags = 0;
    float laeq_db = 0.0f;
    float lzeq_db = 0.0f;
    float lceq_db = 0.0f;
    float laf_max_db = 0.0f;
    float lc_peak_db = 0.0f;
    float dominant_freq_hz = 0.0f;
    int8_t dominant_band_idx = -1;
    AudioClass acoustic_class = AudioClass::UNKNOWN;
    float acoustic_confidence = 0.0f;

    // Synchronized visual observation summary
    bool visual_valid = false;
    VehicleClass primary_visual_class = VehicleClass::UNKNOWN;
    uint32_t visual_active_by_class[kVisionNumClassesWithUnknown] = {};
    uint32_t visual_crossings_by_class[kVisionNumClassesWithUnknown] = {};
    uint32_t visual_total_active = 0;
    uint32_t visual_total_crossings = 0;
};

struct SensorFusionConfig {
    uint64_t sync_window_us = 1500000ULL;    // +/- 1.5 s temporal association window
    float acoustic_event_laeq_threshold_db = 65.0f;
    bool emit_visual_only_crossings = true;
};

struct SensorFusionStats {
    uint32_t total_events = 0;
    uint32_t temporal_correlated_count = 0;
    uint32_t overlapping_source_count = 0;
    uint32_t acoustic_only_count = 0;
    uint32_t visual_only_count = 0;
};

class SensorFusion {
public:
    SensorFusion() noexcept;

    void set_config(const SensorFusionConfig& cfg) noexcept;
    const SensorFusionConfig& config() const noexcept { return config_; }
    void reset() noexcept;

    // Push an acoustic observation; returns true and fills out_event if a fused event is emitted.
    bool push_acoustic(const AcousticObservation& obs, FusedEventRecord* out_event = nullptr) noexcept;

    // Push a visual observation; returns true and fills out_event if a fused event is emitted.
    bool push_visual(const VisualObservation& obs, FusedEventRecord* out_event = nullptr) noexcept;

    // Read recent fused events (newest first). Returns count copied.
    std::size_t recent_events(FusedEventRecord* out_buf, std::size_t max_count) const noexcept;
    const SensorFusionStats& stats() const noexcept { return stats_; }
    std::size_t runtime_sram_bytes() const noexcept { return sizeof(*this); }

private:
    static float semantic_compatibility(AudioClass ac, VehicleClass vc) noexcept;
    static VehicleClass dominant_visual_class(const uint32_t counts[kVisionNumClassesWithUnknown],
                                              bool& out_multi_class) noexcept;
    void record_event(const FusedEventRecord& ev) noexcept;

    SensorFusionConfig config_{};
    AcousticObservation audio_ring_[kFusionObsBufferCapacity] = {};
    std::size_t audio_head_ = 0;
    std::size_t audio_count_ = 0;

    VisualObservation visual_ring_[kFusionObsBufferCapacity] = {};
    std::size_t visual_head_ = 0;
    std::size_t visual_count_ = 0;

    FusedEventRecord event_ring_[kFusionHistoryCapacity] = {};
    std::size_t event_head_ = 0;
    std::size_t event_count_ = 0;

    uint64_t next_event_id_ = 1;
    SensorFusionStats stats_{};
};

}  // namespace suara
