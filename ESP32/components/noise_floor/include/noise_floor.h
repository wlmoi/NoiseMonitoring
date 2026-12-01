#ifndef SUARA_NOISE_FLOOR_H
#define SUARA_NOISE_FLOOR_H

#include "suara_common_types.h"

namespace suara {

// ============================================================================
// Adaptive Background Noise Floor Tracker & EIN / Validated-Range Monitor
// ============================================================================
class NoiseFloorTracker {
public:
    NoiseFloorTracker();

    void reset();
    void set_validated_min_spl(double min_spl_dba);

    // Update periodically (e.g. every block or 100 ms) with LAF and LZF
    void update(double laf_db, double lzf_db, double dt_seconds);

    NoiseFloorSnapshot snapshot(double current_laf_db) const;

private:
    double validated_min_dba_;
    double floor_dba_;
    double floor_dbz_;
    bool   initialized_;
};

} // namespace suara

#endif // SUARA_NOISE_FLOOR_H
