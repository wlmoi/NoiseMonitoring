#include "uncertainty_engine.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace suara {

UncertaintyEngine::UncertaintyEngine()
    : count_(0),
      coverage_k_(2.0),
      correlation_term_sq_(0.0)
{
    reset();
}

void UncertaintyEngine::reset() {
    std::memset(terms_, 0, sizeof(terms_));
    count_ = 0;
    coverage_k_ = 2.0;
    correlation_term_sq_ = 0.0;
}

bool UncertaintyEngine::add_contributor(
    const char*     name,
    UncertaintyType type,
    double          standard_uncertainty_db,
    double          sensitivity_coeff
) {
    if (count_ >= kMaxUncertaintyTerms || !name) {
        return false;
    }
    UncertaintyContributor& c = terms_[count_++];
    std::snprintf(c.name, sizeof(c.name), "%s", name);
    c.type = type;
    c.sensitivity_coeff = sensitivity_coeff;
    if (std::isfinite(standard_uncertainty_db) && standard_uncertainty_db >= 0.0) {
        c.standard_uncertainty_db = standard_uncertainty_db;
        c.known = true;
    } else {
        c.standard_uncertainty_db = NAN;
        c.known = false;
    }
    return true;
}

bool UncertaintyEngine::add_type_b_rectangular(
    const char* name,
    double      half_width_db,
    double      sensitivity_coeff
) {
    double u = (std::isfinite(half_width_db) && half_width_db >= 0.0)
                   ? (half_width_db / std::sqrt(3.0))
                   : NAN;
    return add_contributor(name, UncertaintyType::TYPE_B_RECTANGULAR, u, sensitivity_coeff);
}

bool UncertaintyEngine::add_type_a_repeatability(
    const char* name,
    double      sample_std_db,
    size_t      n_readings,
    double      sensitivity_coeff
) {
    double u = (std::isfinite(sample_std_db) && sample_std_db >= 0.0 && n_readings > 0)
                   ? (sample_std_db / std::sqrt(static_cast<double>(n_readings)))
                   : NAN;
    return add_contributor(name, UncertaintyType::TYPE_A_REPEATABILITY, u, sensitivity_coeff);
}

bool UncertaintyEngine::add_unknown_contributor(const char* name, UncertaintyType type) {
    return add_contributor(name, type, NAN, 1.0);
}

void UncertaintyEngine::populate_for_profile(
    const CalibrationProfile& profile,
    bool                      environment_verified,
    double                    calibrator_expanded_u_db,
    double                    repeatability_std_db,
    size_t                    repeatability_n
) {
    reset();

    // 1. Digital DSP weighting & quantization residual (verified < 0.01 dB)
    add_type_b_rectangular("dsp_weighting_digital", 0.02);

    // 2. Sensitivity reference / calibrator uncertainty
    if (profile.mode == CalibrationMode::MODE_A_FACTORY_ESTIMATE) {
        // Factory estimate is uncalibrated: INMP441 datasheet sensitivity tolerance is +/-3 dB
        // AND individual unit is unverified -> explicitly mark reference unknown!
        add_unknown_contributor("uncalibrated_mic_sensitivity", UncertaintyType::TYPE_B_RECTANGULAR);
    } else {
        // Calibrator expanded uncertainty (k=2) -> u = U_cal / 2
        add_contributor("calibrator_reference", UncertaintyType::TYPE_B_NORMAL, calibrator_expanded_u_db * 0.5);
    }

    // 3. Repeatability (Type A)
    if (std::isfinite(repeatability_std_db) && repeatability_n > 0) {
        add_type_a_repeatability("measurement_repeatability", repeatability_std_db, repeatability_n);
    } else if (profile.mode != CalibrationMode::MODE_A_FACTORY_ESTIMATE && profile.validation_passed) {
        // Conservative default repeatability estimate when Mode B stability <= 0.2 dB passed
        add_type_b_rectangular("short_term_stability", 0.15);
    } else {
        add_unknown_contributor("measurement_repeatability", UncertaintyType::TYPE_A_REPEATABILITY);
    }

    // 4. Frequency response residual across validated 63 Hz - 8 kHz band
    if (profile.mode == CalibrationMode::MODE_C_FREQUENCY_RESPONSE_EQ &&
        std::isfinite(profile.validation_rms_band_error_db)) {
        add_contributor("freq_response_residual", UncertaintyType::TYPE_B_NORMAL,
                        profile.validation_rms_band_error_db);
    } else {
        // Uncompensated INMP441 nominal flatness tolerance across 63 Hz - 8 kHz (~ +/-1.5 dB rectangular)
        add_type_b_rectangular("mic_freq_response_uncomp", 1.5);
    }

    // 5. Enclosure diffraction / directional incidence
    add_type_b_rectangular("enclosure_directional", 0.5);

    // 6. Environmental influence (temp / humidity / static pressure)
    if (environment_verified) {
        add_type_b_rectangular("environmental_influence", 0.3);
    } else {
        add_unknown_contributor("environmental_influence", UncertaintyType::TYPE_B_RECTANGULAR);
    }
}

UncertaintySummary UncertaintyEngine::evaluate(double measured_error_db, double category_b_limit_db) const {
    UncertaintySummary s{};
    std::memset(&s, 0, sizeof(s));
    s.contributor_count = count_;
    s.coverage_factor_k = coverage_k_;
    s.correlation_term_sq = correlation_term_sq_;
    s.measured_error_db = measured_error_db;
    s.complete = (count_ > 0);

    double sum_var = 0.0;
    for (size_t i = 0; i < count_; ++i) {
        s.contributors[i] = terms_[i];
        if (!terms_[i].known || !std::isfinite(terms_[i].standard_uncertainty_db)) {
            s.complete = false;
        } else {
            double cu = terms_[i].sensitivity_coeff * terms_[i].standard_uncertainty_db;
            sum_var += cu * cu;
        }
    }

    double total_var = sum_var + correlation_term_sq_;
    if (!s.complete || total_var < 0.0) {
        s.combined_u_c_db = NAN;
        s.expanded_u_db = NAN;
        s.guard_band_status = GuardBandStatus::UNAVAILABLE;
        return s;
    }

    s.combined_u_c_db = std::sqrt(total_var);
    s.expanded_u_db = coverage_k_ * s.combined_u_c_db;

    if (!std::isfinite(measured_error_db)) {
        s.guard_band_status = GuardBandStatus::UNAVAILABLE;
    } else {
        double abs_err = std::fabs(measured_error_db);
        if (abs_err + s.expanded_u_db <= category_b_limit_db) {
            s.guard_band_status = GuardBandStatus::PASS_CATEGORY_B_3DB;
        } else if (abs_err <= category_b_limit_db) {
            s.guard_band_status = GuardBandStatus::INDETERMINATE_GUARD_BAND;
        } else {
            s.guard_band_status = GuardBandStatus::FAIL_CATEGORY_B_3DB;
        }
    }
    return s;
}

} // namespace suara
