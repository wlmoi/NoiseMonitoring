#ifndef SUARA_UNCERTAINTY_ENGINE_H
#define SUARA_UNCERTAINTY_ENGINE_H

#include "suara_common_types.h"

namespace suara {

// ============================================================================
// GUM (JCGM 100) Measurement Uncertainty & Guard-Band Engine
// ============================================================================
// - Structured Type A (repeatability) + Type B (rectangular/normal/triangular)
//   uncertainty budget with sensitivity coefficients c_i
// - Supports optional correlated contributor covariance term (2*sum r_ij c_i u_i c_j u_j)
// - Coverage factor k = 2.0 (~95% confidence)
// - STRICT HONESTY RULE: Unknown contributors are NEVER silently set to 0.0!
//   If any contributor has known == false (or NAN), summary.complete = false
//   and summary.expanded_u_db = NAN.
// - Guard-band decision rule (JCGM 106 / ILAC G8):
//     Category B engineering target: |error| + U <= 3.0 dB
//     Explicitly separate from IEC 61672 Class 1 (Category C) conformity!
// ============================================================================
class UncertaintyEngine {
public:
    UncertaintyEngine();

    void reset();
    void set_coverage_factor(double k) { coverage_k_ = (k > 0.0) ? k : 2.0; }
    void set_correlation_term_sq(double cov_sum_sq) { correlation_term_sq_ = cov_sum_sq; }

    // Add a known standard uncertainty contributor u_i (already reduced to 1-sigma)
    bool add_contributor(
        const char*     name,
        UncertaintyType type,
        double          standard_uncertainty_db,
        double          sensitivity_coeff = 1.0
    );

    // Helper: add Type B rectangular half-width a_i (u_i = a_i / sqrt(3))
    bool add_type_b_rectangular(const char* name, double half_width_db, double sensitivity_coeff = 1.0);

    // Helper: add Type A repeatability from N repeated readings' sample std dev s (u_i = s / sqrt(N))
    bool add_type_a_repeatability(const char* name, double sample_std_db, size_t n_readings, double sensitivity_coeff = 1.0);

    // Explicitly register an UNKNOWN contributor (prevents false completeness!)
    bool add_unknown_contributor(const char* name, UncertaintyType type);

    // Build default SUARA budget from active calibration profile
    void populate_for_profile(
        const CalibrationProfile& profile,
        bool                      environment_verified,
        double                    calibrator_expanded_u_db = 0.20,
        double                    repeatability_std_db = NAN,
        size_t                    repeatability_n = 0
    );

    // Evaluate combined u_c, expanded U = k*u_c, and Category B (3 dB) guard-band decision
    UncertaintySummary evaluate(double measured_error_db = NAN, double category_b_limit_db = 3.0) const;

private:
    UncertaintyContributor terms_[kMaxUncertaintyTerms];
    size_t                 count_;
    double                 coverage_k_;
    double                 correlation_term_sq_;
};

} // namespace suara

#endif // SUARA_UNCERTAINTY_ENGINE_H
