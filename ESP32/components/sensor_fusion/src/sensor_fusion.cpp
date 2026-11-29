#include "sensor_fusion.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace suara {

SensorFusion::SensorFusion() noexcept {
    reset();
}

void SensorFusion::set_config(const SensorFusionConfig& cfg) noexcept {
    config_ = cfg;
    if (config_.sync_window_us < 100000ULL) {
        config_.sync_window_us = 100000ULL;
    }
}

void SensorFusion::reset() noexcept {
    for (auto& a : audio_ring_) a = AcousticObservation{};
    for (auto& v : visual_ring_) v = VisualObservation{};
    for (auto& e : event_ring_) e = FusedEventRecord{};
    audio_head_ = 0;
    audio_count_ = 0;
    visual_head_ = 0;
    visual_count_ = 0;
    event_head_ = 0;
    event_count_ = 0;
    next_event_id_ = 1;
    stats_ = SensorFusionStats{};
}

float SensorFusion::semantic_compatibility(AudioClass ac, VehicleClass vc) noexcept {
    if (vc == VehicleClass::UNKNOWN || ac == AudioClass::UNKNOWN) return 0.50f;
    switch (ac) {
        case AudioClass::MOTORCYCLE:
            return (vc == VehicleClass::MOTORCYCLE) ? 1.00f : 0.45f;
        case AudioClass::CAR:
            return (vc == VehicleClass::CAR || vc == VehicleClass::VAN) ? 0.95f : 0.50f;
        case AudioClass::HEAVY_VEHICLE:
            return (vc == VehicleClass::HEAVY_VEHICLE) ? 1.00f : (vc == VehicleClass::VAN ? 0.70f : 0.35f);
        case AudioClass::VEHICLE_HORN:
        case AudioClass::SIREN:
            return 0.85f;  // Any road vehicle can co-occur temporally with horn/siren
        default:
            return 0.25f;  // Non-traffic acoustic class (rain/wind/speech/construction/machinery)
    }
}

VehicleClass SensorFusion::dominant_visual_class(const uint32_t counts[kVisionNumClassesWithUnknown],
                                                 bool& out_multi_class) noexcept {
    uint32_t best_cnt = 0;
    std::size_t best_cls = static_cast<std::size_t>(VehicleClass::UNKNOWN);
    uint32_t non_zero_classes = 0;
    for (std::size_t c = 0; c < kVisionNumClassesWithUnknown; ++c) {
        if (counts[c] > 0) {
            ++non_zero_classes;
            if (counts[c] > best_cnt) {
                best_cnt = counts[c];
                best_cls = c;
            }
        }
    }
    out_multi_class = (non_zero_classes >= 2);
    return static_cast<VehicleClass>(best_cls);
}

void SensorFusion::record_event(const FusedEventRecord& ev) noexcept {
    event_ring_[event_head_] = ev;
    event_head_ = (event_head_ + 1) % kFusionHistoryCapacity;
    if (event_count_ < kFusionHistoryCapacity) ++event_count_;

    stats_.total_events++;
    switch (ev.association_type) {
        case FusionAssociationType::TEMPORAL_CORRELATION_ONLY:
            stats_.temporal_correlated_count++;
            break;
        case FusionAssociationType::UNRESOLVED_OVERLAPPING_SOURCES:
            stats_.overlapping_source_count++;
            break;
        case FusionAssociationType::ACOUSTIC_ONLY:
            stats_.acoustic_only_count++;
            break;
        case FusionAssociationType::VISUAL_ONLY:
            stats_.visual_only_count++;
            break;
    }
}

bool SensorFusion::push_acoustic(const AcousticObservation& obs, FusedEventRecord* out_event) noexcept {
    audio_ring_[audio_head_] = obs;
    audio_head_ = (audio_head_ + 1) % kFusionObsBufferCapacity;
    if (audio_count_ < kFusionObsBufferCapacity) ++audio_count_;

    if (!obs.valid) {
        return false;
    }

    const bool trigger = obs.is_event_peak || (std::isfinite(obs.laeq_db) && obs.laeq_db >= config_.acoustic_event_laeq_threshold_db);
    if (!trigger) {
        return false;
    }

    // Build fused record preserving verbatim measured metrology (NEVER altered!)
    FusedEventRecord ev{};
    ev.event_id = next_event_id_++;
    ev.timestamp_us = obs.timestamp_us;
    ev.acoustic_ts_us = obs.timestamp_us;
    ev.spatial_localization_supported = false;
    ev.per_source_spl_estimated = false;

    ev.acoustic_valid = obs.valid;
    ev.acoustic_quality_flags = obs.quality_flags;
    ev.laeq_db = obs.laeq_db;
    ev.lzeq_db = obs.lzeq_db;
    ev.lceq_db = obs.lceq_db;
    ev.laf_max_db = obs.laf_max_db;
    ev.lc_peak_db = obs.lc_peak_db;
    ev.dominant_freq_hz = obs.dominant_freq_hz;
    ev.dominant_band_idx = obs.dominant_band_idx;
    ev.acoustic_class = obs.acoustic_class;
    ev.acoustic_confidence = obs.acoustic_confidence;

    // Search synchronized visual observations within +/- sync_window_us
    bool found_visual = false;
    uint64_t best_abs_dt = config_.sync_window_us + 1ULL;
    const VisualObservation* best_vis = nullptr;
    uint32_t max_simultaneous_tracks = 0;
    uint32_t agg_cross[kVisionNumClassesWithUnknown] = {};
    uint32_t total_cross = 0;

    for (std::size_t i = 0; i < visual_count_; ++i) {
        const VisualObservation& v = visual_ring_[i];
        if (!v.camera_available || !v.frame_valid) continue;
        const uint64_t abs_dt = (obs.timestamp_us >= v.timestamp_us)
                                    ? (obs.timestamp_us - v.timestamp_us)
                                    : (v.timestamp_us - obs.timestamp_us);
        if (abs_dt <= config_.sync_window_us) {
            if (v.total_active_tracks > 0 || v.total_new_crossings > 0) {
                found_visual = true;
                if (v.total_active_tracks > max_simultaneous_tracks) {
                    max_simultaneous_tracks = v.total_active_tracks;
                }
                for (std::size_t c = 0; c < kVisionNumClassesWithUnknown; ++c) {
                    agg_cross[c] += v.new_crossings_by_class[c];
                }
                if (abs_dt < best_abs_dt) {
                    best_abs_dt = abs_dt;
                    best_vis = &v;
                }
            }
        }
    }

    for (std::size_t c = 0; c < kVisionNumClassesWithUnknown; ++c) {
        total_cross += agg_cross[c];
    }

    if (found_visual && best_vis != nullptr) {
        ev.visual_valid = true;
        ev.visual_ts_us = best_vis->timestamp_us;
        ev.time_delta_us = static_cast<int64_t>(obs.timestamp_us) - static_cast<int64_t>(best_vis->timestamp_us);
        std::memcpy(ev.visual_active_by_class, best_vis->active_by_class, sizeof(ev.visual_active_by_class));
        std::memcpy(ev.visual_crossings_by_class, agg_cross, sizeof(agg_cross));
        ev.visual_total_active = max_simultaneous_tracks;
        ev.visual_total_crossings = total_cross;

        bool multi_vis_cls = false;
        ev.primary_visual_class = dominant_visual_class(total_cross > 0 ? agg_cross : best_vis->active_by_class, multi_vis_cls);

        const float time_prox = 1.0f - (static_cast<float>(best_abs_dt) / static_cast<float>(config_.sync_window_us));
        const float sem_compat = semantic_compatibility(obs.acoustic_class, ev.primary_visual_class);
        ev.temporal_correlation_score = std::max(0.0f, std::min(1.0f, 0.55f * time_prox + 0.45f * sem_compat));

        // Explicitly flag overlapping/unresolved sources when >=2 simultaneous tracks/crossings or ambiguous acoustics
        const bool multi_vehicles = (max_simultaneous_tracks >= 2) || (total_cross >= 2) || multi_vis_cls;
        if (multi_vehicles || obs.acoustic_ambiguous) {
            ev.overlapping_sources_detected = true;
            ev.association_type = FusionAssociationType::UNRESOLVED_OVERLAPPING_SOURCES;
        } else {
            ev.overlapping_sources_detected = false;
            ev.association_type = FusionAssociationType::TEMPORAL_CORRELATION_ONLY;
        }
    } else {
        ev.visual_valid = false;
        ev.overlapping_sources_detected = obs.acoustic_ambiguous;
        ev.association_type = obs.acoustic_ambiguous
                                  ? FusionAssociationType::UNRESOLVED_OVERLAPPING_SOURCES
                                  : FusionAssociationType::ACOUSTIC_ONLY;
        ev.temporal_correlation_score = 0.0f;
    }

    record_event(ev);
    if (out_event) *out_event = ev;
    return true;
}

bool SensorFusion::push_visual(const VisualObservation& obs, FusedEventRecord* out_event) noexcept {
    visual_ring_[visual_head_] = obs;
    visual_head_ = (visual_head_ + 1) % kFusionObsBufferCapacity;
    if (visual_count_ < kFusionObsBufferCapacity) ++visual_count_;

    if (!obs.camera_available || !obs.frame_valid || obs.total_new_crossings == 0 || !config_.emit_visual_only_crossings) {
        return false;
    }

    // Check if an acoustic observation exists within sync_window_us
    const AcousticObservation* best_aud = nullptr;
    uint64_t best_abs_dt = config_.sync_window_us + 1ULL;
    for (std::size_t i = 0; i < audio_count_; ++i) {
        const AcousticObservation& a = audio_ring_[i];
        if (!a.valid) continue;
        const uint64_t abs_dt = (obs.timestamp_us >= a.timestamp_us)
                                    ? (obs.timestamp_us - a.timestamp_us)
                                    : (a.timestamp_us - obs.timestamp_us);
        if (abs_dt <= config_.sync_window_us && abs_dt < best_abs_dt) {
            best_abs_dt = abs_dt;
            best_aud = &a;
        }
    }

    FusedEventRecord ev{};
    ev.event_id = next_event_id_++;
    ev.timestamp_us = obs.timestamp_us;
    ev.visual_ts_us = obs.timestamp_us;
    ev.visual_valid = true;
    ev.spatial_localization_supported = false;
    ev.per_source_spl_estimated = false;

    std::memcpy(ev.visual_active_by_class, obs.active_by_class, sizeof(ev.visual_active_by_class));
    std::memcpy(ev.visual_crossings_by_class, obs.new_crossings_by_class, sizeof(ev.visual_crossings_by_class));
    ev.visual_total_active = obs.total_active_tracks;
    ev.visual_total_crossings = obs.total_new_crossings;

    bool multi_vis = false;
    ev.primary_visual_class = dominant_visual_class(obs.new_crossings_by_class, multi_vis);

    if (best_aud != nullptr) {
        ev.acoustic_valid = true;
        ev.acoustic_ts_us = best_aud->timestamp_us;
        ev.time_delta_us = static_cast<int64_t>(best_aud->timestamp_us) - static_cast<int64_t>(obs.timestamp_us);
        ev.acoustic_quality_flags = best_aud->quality_flags;
        ev.laeq_db = best_aud->laeq_db;
        ev.lzeq_db = best_aud->lzeq_db;
        ev.lceq_db = best_aud->lceq_db;
        ev.laf_max_db = best_aud->laf_max_db;
        ev.lc_peak_db = best_aud->lc_peak_db;
        ev.dominant_freq_hz = best_aud->dominant_freq_hz;
        ev.dominant_band_idx = best_aud->dominant_band_idx;
        ev.acoustic_class = best_aud->acoustic_class;
        ev.acoustic_confidence = best_aud->acoustic_confidence;

        const float time_prox = 1.0f - (static_cast<float>(best_abs_dt) / static_cast<float>(config_.sync_window_us));
        const float sem_compat = semantic_compatibility(best_aud->acoustic_class, ev.primary_visual_class);
        ev.temporal_correlation_score = std::max(0.0f, std::min(1.0f, 0.55f * time_prox + 0.45f * sem_compat));

        if (obs.total_active_tracks >= 2 || obs.total_new_crossings >= 2 || multi_vis || best_aud->acoustic_ambiguous) {
            ev.overlapping_sources_detected = true;
            ev.association_type = FusionAssociationType::UNRESOLVED_OVERLAPPING_SOURCES;
        } else {
            ev.overlapping_sources_detected = false;
            ev.association_type = FusionAssociationType::TEMPORAL_CORRELATION_ONLY;
        }
    } else {
        ev.acoustic_valid = false;
        ev.association_type = FusionAssociationType::VISUAL_ONLY;
        ev.temporal_correlation_score = 0.0f;
    }

    record_event(ev);
    if (out_event) *out_event = ev;
    return true;
}

std::size_t SensorFusion::recent_events(FusedEventRecord* out_buf, std::size_t max_count) const noexcept {
    if (!out_buf || max_count == 0 || event_count_ == 0) return 0;
    const std::size_t n = std::min(max_count, event_count_);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t idx = (event_head_ + kFusionHistoryCapacity - 1 - i) % kFusionHistoryCapacity;
        out_buf[i] = event_ring_[idx];
    }
    return n;
}

}  // namespace suara
