#pragma once

#include <cstddef>
#include <cstdint>

#include "vision_classifier.h"

namespace suara {

constexpr std::size_t kTrackerMaxTracks = 24;

struct CountingLine {
    float x1 = 10.0f;
    float y1 = 60.0f;
    float x2 = 150.0f;
    float y2 = 60.0f;
    bool enabled = true;
};

struct TrackerConfig {
    VisionRoi roi{0, 0, kVisionMaxWidth, kVisionMaxHeight};
    CountingLine counting_line{};
    uint16_t min_hits_to_confirm = 2;       // Lifecycle confirmation hysteresis
    uint16_t max_missed_frames = 5;         // Deletion hysteresis
    float min_iou_match = 0.08f;            // Minimum IoU or distance gate
    float max_centroid_dist_px = 36.0f;     // Maximum centroid jump gate
    float kalman_alpha = 0.65f;             // Position correction gain
    float kalman_beta = 0.25f;              // Velocity correction gain
    float class_smooth_alpha = 0.40f;       // Class probability EMA per track
};

struct TrackedObject {
    uint32_t track_id = 0;
    bool active = false;
    bool confirmed = false;

    uint16_t x = 0;
    uint16_t y = 0;
    uint16_t w = 0;
    uint16_t h = 0;
    float cx = 0.0f;
    float cy = 0.0f;
    float prev_cx = 0.0f;
    float prev_cy = 0.0f;

    // Uncalibrated image-plane pixel velocity (pixels/sec) for tracking prediction ONLY.
    // NEVER report as calibrated physical vehicle speed (km/h)!
    float vx_px_s = 0.0f;
    float vy_px_s = 0.0f;
    bool speed_calibrated = false;

    VehicleClass label = VehicleClass::UNKNOWN;
    float confidence = 0.0f;
    float class_probs[kVisionNumClasses] = {};

    uint16_t age_frames = 0;
    uint16_t hits = 0;
    uint16_t missed_frames = 0;
    bool crossed_line = false;
    int8_t crossing_direction = 0;  // +1 positive side crossing, -1 negative side crossing
    uint64_t first_seen_us = 0;
    uint64_t last_seen_us = 0;
};

struct VehicleCountSummary {
    uint32_t by_class[kVisionNumClassesWithUnknown] = {};
    uint32_t total = 0;
    uint32_t dir_in = 0;
    uint32_t dir_out = 0;
};

struct TrackerFrameOutput {
    uint64_t timestamp_us = 0;
    uint8_t active_track_count = 0;
    uint8_t confirmed_track_count = 0;
    TrackedObject tracks[kTrackerMaxTracks] = {};
    VehicleCountSummary session_counts{};
    VehicleCountSummary frame_new_crossings{};
    uint32_t active_by_class[kVisionNumClassesWithUnknown] = {};
    uint32_t update_time_us = 0;
    bool speed_calibrated = false;  // Explicitly false: no homography/radar speed calibration
};

class ObjectTracker {
public:
    ObjectTracker() noexcept;

    void set_config(const TrackerConfig& cfg) noexcept;
    const TrackerConfig& config() const noexcept { return config_; }

    void reset() noexcept;
    void reset_counts() noexcept;
    void reset_tracks() noexcept;

    // Update tracks from current frame detections (zero heap allocation).
    TrackerFrameOutput update(const VisionDetection* detections,
                              uint8_t detection_count,
                              uint64_t timestamp_us) noexcept;

    const VehicleCountSummary& session_counts() const noexcept { return session_counts_; }
    std::size_t runtime_sram_bytes() const noexcept { return sizeof(*this); }

private:
    static float compute_iou(const TrackedObject& trk, const VisionDetection& det) noexcept;
    static int8_t check_line_crossing(float x0, float y0, float x1, float y1,
                                      const CountingLine& line) noexcept;
    bool inside_roi(float cx, float cy) const noexcept;

    TrackerConfig config_{};
    TrackedObject tracks_[kTrackerMaxTracks] = {};
    VehicleCountSummary session_counts_{};
    uint32_t next_track_id_ = 1;
    uint64_t last_timestamp_us_ = 0;
};

}  // namespace suara
