#ifndef SUARA_FILTER_OPTIMIZER_H
#define SUARA_FILTER_OPTIMIZER_H

#include "suara_common_types.h"
#include "acoustic_math.h"

namespace suara {

struct FreqResponsePoint {
    double freq_hz;
    double target_corr_db; // Desired correction = reference_db - device_db
    double weight;         // Relative optimization weight (default 1.0)
};

struct OptimizerConfig {
    uint8_t num_sections       = 6;      // Bounded 4..8 SOS peaking sections
    double  fs_hz              = 48000.0;
    double  max_section_gain_db = 6.0;   // Conservative +/-6 dB cap per section
    double  max_total_gain_db   = 6.0;   // Conservative +/-6 dB cap across cascade
    double  min_q              = 0.35;
    double  max_q              = 3.5;
    double  max_pole_radius    = 0.995;  // Strict BIBO stability margin
    double  min_freq_hz        = 63.0;   // Validated hardware range lower bound
    double  max_freq_hz        = 8000.0; // Validated hardware range upper bound
    uint16_t max_iterations    = 80;     // Deterministic bounded iteration cap
    double  validation_max_err_db = 3.0; // Independent validation gate
};

struct OptimizerResult {
    bool         success;
    bool         stability_ok;
    bool         gain_bounds_ok;
    bool         validation_passed;
    uint8_t      sos_count;
    BiquadCoeffs sos[kMaxCompSosSections];
    double       section_freq_hz[kMaxCompSosSections];
    double       section_gain_db[kMaxCompSosSections];
    double       section_q[kMaxCompSosSections];
    double       max_pole_radius;
    double       max_abs_gain_db;
    double       train_rms_before_db;
    double       train_rms_after_db;
    double       train_max_after_db;
    double       val_rms_before_db;
    double       val_rms_after_db;
    double       val_max_after_db;
    uint16_t     iterations_run;
    char         reason[96];
};

// ============================================================================
// Bounded On-Device Parametric SOS Frequency-Response Compensation Optimizer
// ============================================================================
class FilterOptimizer {
public:
    static constexpr size_t kMaxPoints = 64;

    FilterOptimizer() = default;

    // Synthesize a bounded 4..8 SOS parametric EQ compensation cascade from
    // training points and verify against independent validation points (if provided).
    OptimizerResult optimize(
        const FreqResponsePoint* train_pts,
        size_t                   train_count,
        const FreqResponsePoint* val_pts,
        size_t                   val_count,
        const OptimizerConfig&   cfg = OptimizerConfig{}
    ) const;

    // Evaluate total cascade response (dB) at a given frequency
    static double evaluate_cascade_db(
        const BiquadCoeffs* sos,
        size_t              count,
        double              freq_hz,
        double              fs_hz
    );
};

} // namespace suara

#endif // SUARA_FILTER_OPTIMIZER_H
