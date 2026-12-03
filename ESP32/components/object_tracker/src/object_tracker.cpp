#include "object_tracker.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef ESP_PLATFORM
#include "esp_timer.h"
#else
#include <chrono>
#endif

namespace suara {

namespace {

inline uint64_t tracker_time_us() noexcept {
#ifdef ESP_PLATFORM
    return static_cast<uint64_t>(esp_timer_get_time());
#else
    using clock = std::chrono::steady_clock;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(clock::now().time_since_epoch()).count());
#endif
}

inline float cross2d(float ax, float ay, float bx, float by) noexcept {
    return ax * by - ay * bx;
}

}  // namespace

ObjectTracker::ObjectTracker() noexcept {
    reset();
}

void ObjectTracker::set_config(const TrackerConfig& cfg) noexcept {
    config_ = cfg;
    if (config_.min_hits_to_confirm == 0) config_.min_hits_to_confirm = 1;
    if (config_.max_missed_frames == 0) config_.max_missed_frames = 1;
}

void ObjectTracker::reset() noexcept {
    reset_tracks();
    reset_counts();
    next_track_id_ = 1;
}

void ObjectTracker::reset_tracks() noexcept {
    for (auto& t : tracks_) t = TrackedObject{};
    last_timestamp_us_ = 0;
}

void ObjectTracker::reset_counts() noexcept {
    session_counts_ = VehicleCountSummary{};
}

bool ObjectTracker::inside_roi(float cx, float cy) const noexcept {
    return cx >= static_cast<float>(config_.roi.x) &&
           cx <= static_cast<float>(config_.roi.x + config_.roi.w) &&
           cy >= static_cast<float>(config_.roi.y) &&
           cy <= static_cast<float>(config_.roi.y + config_.roi.h);
}

float ObjectTracker::compute_iou(const TrackedObject& trk, const VisionDetection& det) noexcept {
    const float x1 = std::max(static_cast<float>(trk.x), static_cast<float>(det.x));
    const float y1 = std::max(static_cast<float>(trk.y), static_cast<float>(det.y));
    const float x2 = std::min(static_cast<float>(trk.x + trk.w), static_cast<float>(det.x + det.w));
    const float y2 = std::min(static_cast<float>(trk.y + trk.h), static_cast<float>(det.y + det.h));
    if (x2 <= x1 || y2 <= y1) return 0.0f;
    const float inter = (x2 - x1) * (y2 - y1);
    const float a_t = static_cast<float>(trk.w) * static_cast<float>(trk.h);
    const float a_d = static_cast<float>(det.w) * static_cast<float>(det.h);
    const float uni = a_t + a_d - inter;
    return uni > 1e-5f ? (inter / uni) : 0.0f;
}

int8_t ObjectTracker::check_line_crossing(float x0, float y0, float x1, float y1,
                                          const CountingLine& line) noexcept {
    if (!line.enabled) return 0;
    const float lx = line.x2 - line.x1;
    const float ly = line.y2 - line.y1;
    const float s0 = cross2d(lx, ly, x0 - line.x1, y0 - line.y1);
    const float s1 = cross2d(lx, ly, x1 - line.x1, y1 - line.y1);
    if ((s0 < 0.0f && s1 >= 0.0f) || (s0 > 0.0f && s1 <= 0.0f)) {
        // Check segment intersection projection within counting line span
        const float dx = x1 - x0;
        const float dy = y1 - y0;
        const float denom = cross2d(dx, dy, lx, ly);
        if (std::fabs(denom) < 1e-6f) return 0;
        const float u = cross2d(line.x1 - x0, line.y1 - y0, dx, dy) / denom;
        if (u >= -0.05f && u <= 1.05f) {
            return (s1 >= s0) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
        }
    }
    return 0;
}

TrackerFrameOutput ObjectTracker::update(const VisionDetection* detections,
                                         uint8_t detection_count,
                                         uint64_t timestamp_us) noexcept {
    const uint64_t t0 = tracker_time_us();
    TrackerFrameOutput out{};
    out.timestamp_us = timestamp_us;
    out.speed_calibrated = false;

    float dt_s = 0.2f;
    if (last_timestamp_us_ > 0 && timestamp_us > last_timestamp_us_) {
        dt_s = static_cast<float>(timestamp_us - last_timestamp_us_) * 1e-6f;
        if (dt_s < 0.01f) dt_s = 0.01f;
        if (dt_s > 2.0f) dt_s = 2.0f;
    }
    last_timestamp_us_ = timestamp_us;

    const uint8_t n_det = detection_count > kVisionMaxDetections ? static_cast<uint8_t>(kVisionMaxDetections) : detection_count;

    // 1. Predict step (Kalman-lite constant-velocity prediction in image plane)
    float pred_cx[kTrackerMaxTracks] = {};
    float pred_cy[kTrackerMaxTracks] = {};
    for (std::size_t i = 0; i < kTrackerMaxTracks; ++i) {
        if (!tracks_[i].active) continue;
        tracks_[i].prev_cx = tracks_[i].cx;
        tracks_[i].prev_cy = tracks_[i].cy;
        pred_cx[i] = tracks_[i].cx + tracks_[i].vx_px_s * dt_s;
        pred_cy[i] = tracks_[i].cy + tracks_[i].vy_px_s * dt_s;
        tracks_[i].age_frames++;
    }

    // 2. Greedy lowest-cost association combining IoU + normalized centroid distance
    bool trk_matched[kTrackerMaxTracks] = {};
    bool det_matched[kVisionMaxDetections] = {};

    for (std::size_t round = 0; round < kTrackerMaxTracks; ++round) {
        float best_cost = 1e9f;
        int best_t = -1;
        int best_d = -1;

        for (std::size_t ti = 0; ti < kTrackerMaxTracks; ++ti) {
            if (!tracks_[ti].active || trk_matched[ti]) continue;
            for (uint8_t di = 0; di < n_det; ++di) {
                if (det_matched[di] || !detections) continue;
                const VisionDetection& det = detections[di];
                if (!inside_roi(det.cx, det.cy)) continue;
                const float dx = det.cx - pred_cx[ti];
                const float dy = det.cy - pred_cy[ti];
                const float dist = std::sqrt(dx * dx + dy * dy);
                const float iou = compute_iou(tracks_[ti], det);
                if (dist > config_.max_centroid_dist_px && iou < config_.min_iou_match) {
                    continue;
                }
                const float cost = (dist / std::max(config_.max_centroid_dist_px, 1.0f)) + (1.0f - iou);
                if (cost < best_cost) {
                    best_cost = cost;
                    best_t = static_cast<int>(ti);
                    best_d = static_cast<int>(di);
                }
            }
        }

        if (best_t < 0 || best_d < 0) break;

        trk_matched[best_t] = true;
        det_matched[best_d] = true;

        TrackedObject& trk = tracks_[best_t];
        const VisionDetection& det = detections[best_d];

        // Alpha-Beta Kalman-lite position & pixel-velocity update
        const float rx = det.cx - pred_cx[best_t];
        const float ry = det.cy - pred_cy[best_t];
        trk.cx = pred_cx[best_t] + config_.kalman_alpha * rx;
        trk.cy = pred_cy[best_t] + config_.kalman_alpha * ry;
        trk.vx_px_s += (config_.kalman_beta / dt_s) * rx;
        trk.vy_px_s += (config_.kalman_beta / dt_s) * ry;
        trk.speed_calibrated = false;

        trk.x = det.x;
        trk.y = det.y;
        trk.w = det.w;
        trk.h = det.h;
        trk.hits++;
        trk.missed_frames = 0;
        trk.last_seen_us = timestamp_us;
        if (trk.hits >= config_.min_hits_to_confirm) {
            trk.confirmed = true;
        }

        // Smooth class probabilities over track lifetime
        if (det.classified) {
            const float a = config_.class_smooth_alpha;
            float best_p = -1.0f;
            std::size_t best_c = static_cast<std::size_t>(VehicleClass::UNKNOWN);
            for (std::size_t c = 0; c < kVisionNumClasses; ++c) {
                trk.class_probs[c] = (trk.hits <= 1)
                                         ? det.class_probs[c]
                                         : (a * det.class_probs[c] + (1.0f - a) * trk.class_probs[c]);
                if (trk.class_probs[c] > best_p) {
                    best_p = trk.class_probs[c];
                    best_c = c;
                }
            }
            trk.confidence = best_p;
            trk.label = (best_p >= 0.40f) ? static_cast<VehicleClass>(best_c) : VehicleClass::UNKNOWN;
        } else if (trk.hits <= 1) {
            trk.label = VehicleClass::UNKNOWN;
            trk.confidence = 0.0f;
        }

        // Virtual counting line crossing check (confirmed tracks only, count once per track)
        if (trk.confirmed && !trk.crossed_line) {
            const int8_t dir = check_line_crossing(trk.prev_cx, trk.prev_cy, trk.cx, trk.cy, config_.counting_line);
            if (dir != 0) {
                trk.crossed_line = true;
                trk.crossing_direction = dir;
                const std::size_t cidx = static_cast<std::size_t>(trk.label) < kVisionNumClassesWithUnknown
                                             ? static_cast<std::size_t>(trk.label)
                                             : static_cast<std::size_t>(VehicleClass::UNKNOWN);
                session_counts_.by_class[cidx]++;
                session_counts_.total++;
                out.frame_new_crossings.by_class[cidx]++;
                out.frame_new_crossings.total++;
                if (dir > 0) {
                    session_counts_.dir_in++;
                    out.frame_new_crossings.dir_in++;
                } else {
                    session_counts_.dir_out++;
                    out.frame_new_crossings.dir_out++;
                }
            }
        }
    }

    // 3. Age unmatched tracks & prune stale tracks
    for (std::size_t ti = 0; ti < kTrackerMaxTracks; ++ti) {
        if (!tracks_[ti].active || trk_matched[ti]) continue;
        tracks_[ti].missed_frames++;
        tracks_[ti].cx = pred_cx[ti];
        tracks_[ti].cy = pred_cy[ti];
        if (tracks_[ti].missed_frames > config_.max_missed_frames) {
            tracks_[ti] = TrackedObject{};
        }
    }

    // 4. Spawn new tracks for unmatched in-ROI detections
    for (uint8_t di = 0; di < n_det; ++di) {
        if (det_matched[di] || !detections) continue;
        const VisionDetection& det = detections[di];
        if (!inside_roi(det.cx, det.cy)) continue;
        for (std::size_t ti = 0; ti < kTrackerMaxTracks; ++ti) {
            if (!tracks_[ti].active) {
                TrackedObject trk{};
                trk.track_id = next_track_id_++;
                trk.active = true;
                trk.confirmed = (config_.min_hits_to_confirm <= 1);
                trk.x = det.x;
                trk.y = det.y;
                trk.w = det.w;
                trk.h = det.h;
                trk.cx = det.cx;
                trk.cy = det.cy;
                trk.prev_cx = det.cx;
                trk.prev_cy = det.cy;
                trk.speed_calibrated = false;
                trk.label = det.classified ? det.label : VehicleClass::UNKNOWN;
                trk.confidence = det.classified ? det.confidence : 0.0f;
                std::memcpy(trk.class_probs, det.class_probs, sizeof(trk.class_probs));
                trk.age_frames = 1;
                trk.hits = 1;
                trk.first_seen_us = timestamp_us;
                trk.last_seen_us = timestamp_us;
                tracks_[ti] = trk;
                break;
            }
        }
    }

    // 5. Pack output summary
    for (std::size_t ti = 0; ti < kTrackerMaxTracks; ++ti) {
        if (!tracks_[ti].active) continue;
        out.tracks[out.active_track_count++] = tracks_[ti];
        if (tracks_[ti].confirmed) {
            out.confirmed_track_count++;
            const std::size_t cidx = static_cast<std::size_t>(tracks_[ti].label) < kVisionNumClassesWithUnknown
                                         ? static_cast<std::size_t>(tracks_[ti].label)
                                         : static_cast<std::size_t>(VehicleClass::UNKNOWN);
            out.active_by_class[cidx]++;
        }
    }
    out.session_counts = session_counts_;
    out.update_time_us = static_cast<uint32_t>(tracker_time_us() - t0);
    return out;
}

}  // namespace suara
