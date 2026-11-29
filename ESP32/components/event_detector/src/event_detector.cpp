#include "event_detector.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace suara {

EventDetector::EventDetector()
    : active_(false),
      impulsive_now_(false),
      next_event_id_(1),
      current_exposure_pa2_s_(0.0),
      prev_laf_db_(NAN),
      history_head_(0),
      history_count_(0)
{
    reset();
}

void EventDetector::reset() {
    active_ = false;
    impulsive_now_ = false;
    current_exposure_pa2_s_ = 0.0;
    prev_laf_db_ = NAN;
    std::memset(&current_, 0, sizeof(current_));
    std::memset(history_, 0, sizeof(history_));
    history_head_ = 0;
    history_count_ = 0;
}

void EventDetector::configure(const EventDetectorConfig& cfg) {
    cfg_ = cfg;
    if (cfg_.hysteresis_db < 0.5) cfg_.hysteresis_db = 0.5;
    if (cfg_.min_duration_s < 0.05) cfg_.min_duration_s = 0.05;
}

void EventDetector::push_history(const AcousticEvent& ev) {
    history_[history_head_] = ev;
    history_head_ = (history_head_ + 1) % kMaxEventHistory;
    if (history_count_ < kMaxEventHistory) {
        ++history_count_;
    }
}

bool EventDetector::update(
    uint64_t timestamp_us,
    double   dt_seconds,
    double   laf_db,
    double   lceq_1s_db,
    double   block_lc_peak_db,
    double   noise_floor_dba,
    double   dominant_freq_hz
) {
    if (!std::isfinite(laf_db) || dt_seconds <= 0.0) {
        impulsive_now_ = false;
        return false;
    }

    // Impulsive detection via crest factor OR rapid LAF rise
    double crest_c = (std::isfinite(block_lc_peak_db) && std::isfinite(lceq_1s_db))
                         ? (block_lc_peak_db - lceq_1s_db)
                         : 0.0;
    double rapid_rise = std::isfinite(prev_laf_db_) ? (laf_db - prev_laf_db_) : 0.0;
    impulsive_now_ = (crest_c >= cfg_.impulse_crest_db) || (rapid_rise >= cfg_.impulse_rise_db);
    prev_laf_db_ = laf_db;

    double thresh = cfg_.threshold_dba;
    if (cfg_.use_relative_to_floor && std::isfinite(noise_floor_dba)) {
        thresh = noise_floor_dba + cfg_.relative_margin_db;
    }

    bool finalized = false;
    double inst_pa2 = kReferencePressureSq * std::pow(10.0, laf_db / 10.0);

    if (!active_) {
        if (laf_db >= thresh) {
            active_ = true;
            std::memset(&current_, 0, sizeof(current_));
            current_.event_id = next_event_id_++;
            current_.type = impulsive_now_ ? AcousticEventType::IMPULSIVE_TRANSIENT
                                           : AcousticEventType::THRESHOLD_EXCEEDANCE;
            current_.start_time_us = timestamp_us;
            current_.end_time_us = timestamp_us;
            current_.duration_s = dt_seconds;
            current_.peak_laf_db = laf_db;
            current_.peak_lc_db = std::isfinite(block_lc_peak_db) ? block_lc_peak_db : laf_db;
            current_.dominant_freq_hz = dominant_freq_hz;
            current_.active = true;
            current_exposure_pa2_s_ = inst_pa2 * dt_seconds;
            current_.event_lae_db = math::exposure_pa2s_to_db(current_exposure_pa2_s_);
        }
    } else {
        current_.end_time_us = timestamp_us;
        current_.duration_s += dt_seconds;
        if (laf_db > current_.peak_laf_db) {
            current_.peak_laf_db = laf_db;
            current_.dominant_freq_hz = dominant_freq_hz;
        }
        if (std::isfinite(block_lc_peak_db) && block_lc_peak_db > current_.peak_lc_db) {
            current_.peak_lc_db = block_lc_peak_db;
        }
        if (impulsive_now_) {
            current_.type = AcousticEventType::IMPULSIVE_TRANSIENT;
        }
        current_exposure_pa2_s_ += inst_pa2 * dt_seconds;
        current_.event_lae_db = math::exposure_pa2s_to_db(current_exposure_pa2_s_);

        if (laf_db < (thresh - cfg_.hysteresis_db)) {
            active_ = false;
            current_.active = false;
            if (current_.duration_s >= cfg_.min_duration_s) {
                push_history(current_);
                finalized = true;
            }
        }
    }

    return finalized;
}

bool EventDetector::get_recent_event(size_t idx_from_latest, AcousticEvent& out) const {
    if (idx_from_latest >= history_count_) {
        return false;
    }
    size_t pos = (history_head_ + kMaxEventHistory - 1 - idx_from_latest) % kMaxEventHistory;
    out = history_[pos];
    return true;
}

} // namespace suara
