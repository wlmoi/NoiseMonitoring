#ifndef SUARA_EVENT_DETECTOR_H
#define SUARA_EVENT_DETECTOR_H

#include "suara_common_types.h"
#include "acoustic_math.h"

namespace suara {

struct EventDetectorConfig {
    double threshold_dba         = 70.0;  // Absolute trigger threshold (dBA)
    bool   use_relative_to_floor = false; // If true: trigger = noise_floor + relative_margin_db
    double relative_margin_db    = 10.0;
    double hysteresis_db         = 3.0;   // End event below (threshold - hysteresis)
    double min_duration_s        = 0.5;   // Minimum event duration to commit to history
    double impulse_crest_db      = 15.0;  // LCpeak - LCeq_1s >= 15 dB -> impulsive
    double impulse_rise_db       = 10.0;  // Rapid LAF jump >= 10 dB in <= 125 ms -> impulsive
};

// ============================================================================
// Acoustic Event & Impulsive Transient Detector
// ============================================================================
class EventDetector {
public:
    EventDetector();

    void reset();
    void configure(const EventDetectorConfig& cfg);
    const EventDetectorConfig& config() const { return cfg_; }

    // Update once per DSP block; returns true if an event just finalized
    bool update(
        uint64_t timestamp_us,
        double   dt_seconds,
        double   laf_db,
        double   lceq_1s_db,
        double   block_lc_peak_db,
        double   noise_floor_dba,
        double   dominant_freq_hz
    );

    bool is_event_active() const { return active_; }
    bool is_impulsive_now() const { return impulsive_now_; }
    const AcousticEvent& active_event() const { return current_; }

    size_t history_count() const { return history_count_; }
    // idx = 0 is most recent completed event
    bool get_recent_event(size_t idx_from_latest, AcousticEvent& out) const;

private:
    void push_history(const AcousticEvent& ev);

    EventDetectorConfig cfg_;
    bool                active_;
    bool                impulsive_now_;
    uint32_t            next_event_id_;
    AcousticEvent       current_;
    double              current_exposure_pa2_s_;
    double              prev_laf_db_;

    AcousticEvent       history_[kMaxEventHistory];
    size_t              history_head_;
    size_t              history_count_;
};

} // namespace suara

#endif // SUARA_EVENT_DETECTOR_H
