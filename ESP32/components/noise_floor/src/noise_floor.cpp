#include "noise_floor.h"
#include <algorithm>
#include <cmath>

namespace suara {

NoiseFloorTracker::NoiseFloorTracker()
    : validated_min_dba_(40.0), // Above INMP441 ~33 dBA EIN + 7 dB margin
      floor_dba_(NAN),
      floor_dbz_(NAN),
      initialized_(false) {}

void NoiseFloorTracker::reset() {
    floor_dba_ = NAN;
    floor_dbz_ = NAN;
    initialized_ = false;
}

void NoiseFloorTracker::set_validated_min_spl(double min_spl_dba) {
    if (std::isfinite(min_spl_dba)) {
        validated_min_dba_ = min_spl_dba;
    }
}

void NoiseFloorTracker::update(double laf_db, double lzf_db, double dt_seconds) {
    if (!std::isfinite(laf_db) || dt_seconds <= 0.0) {
        return;
    }

    if (!initialized_) {
        floor_dba_ = laf_db;
        floor_dbz_ = std::isfinite(lzf_db) ? lzf_db : laf_db;
        initialized_ = true;
        return;
    }

    // Asymmetric minimum-statistics tracker:
    //   - Drops quickly (tau = 2.0 s) when ambient level falls below floor estimate
    //   - Rises slowly (tau = 30.0 s) when ambient level is persistently above floor
    double alpha_down = 1.0 - std::exp(-dt_seconds / 2.0);
    double alpha_up   = 1.0 - std::exp(-dt_seconds / 30.0);

    double a_a = (laf_db < floor_dba_) ? alpha_down : alpha_up;
    floor_dba_ += a_a * (laf_db - floor_dba_);

    if (std::isfinite(lzf_db)) {
        double a_z = (lzf_db < floor_dbz_) ? alpha_down : alpha_up;
        floor_dbz_ += a_z * (lzf_db - floor_dbz_);
    }
}

NoiseFloorSnapshot NoiseFloorTracker::snapshot(double current_laf_db) const {
    NoiseFloorSnapshot s{};
    s.valid = initialized_;
    if (!initialized_) {
        s.estimated_floor_dba = NAN;
        s.estimated_floor_dbz = NAN;
        s.current_snr_db = NAN;
        s.below_validated_range = false;
        return s;
    }
    s.estimated_floor_dba = floor_dba_;
    s.estimated_floor_dbz = floor_dbz_;
    s.current_snr_db = std::isfinite(current_laf_db) ? (current_laf_db - floor_dba_) : NAN;
    s.below_validated_range = std::isfinite(current_laf_db) && (current_laf_db < validated_min_dba_);
    return s;
}

} // namespace suara
