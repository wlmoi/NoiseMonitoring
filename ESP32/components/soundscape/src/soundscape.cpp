#include "soundscape.h"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace suara {
namespace soundscape {

double SpatialCell::meanLaeqDb() const {
    if (sample_count == 0 || sum_energy_a <= 0.0) return NAN;
    return 10.0 * std::log10(sum_energy_a / static_cast<double>(sample_count));
}

double SpatialCell::meanLzeqDb() const {
    if (sample_count == 0 || sum_energy_z <= 0.0) return NAN;
    return 10.0 * std::log10(sum_energy_z / static_cast<double>(sample_count));
}

SoundscapeAnalyzer::SoundscapeAnalyzer(double grid_step_deg, size_t max_cells)
    : grid_step_deg_(grid_step_deg > 1e-6 ? grid_step_deg : 0.0005),
      max_cells_(max_cells > 4 ? max_cells : 64) {
    // Editable documented reference profiles (regulatory text verification required before legal use)
    profiles_ = {
        {"KEP48_RESIDENTIAL", "KEP-48/MENLH/11/1996 Perumahan & Pemukiman (Verify Official Text)", "Residential", 55.0, 55.0, 3.0, true},
        {"KEP48_COMMERCIAL",  "KEP-48/MENLH/11/1996 Perdagangan & Jasa (Verify Official Text)", "Commercial", 70.0, 70.0, 3.0, true},
        {"KEP48_OFFICE",      "KEP-48/MENLH/11/1996 Perkantoran & Perdagangan (Verify Official Text)", "Office", 65.0, 65.0, 3.0, true},
        {"KEP48_INDUSTRIAL",  "KEP-48/MENLH/11/1996 Industri (Verify Official Text)", "Industrial", 70.0, 70.0, 3.0, true},
        {"KEP48_HOSPITAL",    "KEP-48/MENLH/11/1996 Rumah Sakit / Sekolah (Verify Official Text)", "Sensitive", 55.0, 55.0, 3.0, true},
        {"SNI8427_LSM",       "SNI 8427:2017 Environmental Lsm Screening (Verify Official Text)", "General", 55.0, 55.0, 3.0, true},
    };
}

void SoundscapeAnalyzer::reset() {
    cells_.clear();
    rejected_invalid_gps_ = 0;
    total_accepted_ = 0;
    for (int i = 0; i < 24; ++i) {
        hourly_energy_a_[i] = 0.0;
        hourly_count_[i] = 0;
    }
}

bool SoundscapeAnalyzer::addObservation(bool gps_valid, double lat_deg, double lon_deg,
                                        double laeq_db, double lzeq_db, uint8_t hour_of_day) {
    if (!std::isfinite(laeq_db)) {
        return false;
    }
    if (hour_of_day < 24) {
        hourly_energy_a_[hour_of_day] += std::pow(10.0, laeq_db / 10.0);
        hourly_count_[hour_of_day]++;
    }

    if (!gps_valid || !std::isfinite(lat_deg) || !std::isfinite(lon_deg) ||
        std::fabs(lat_deg) > 90.0 || std::fabs(lon_deg) > 180.0 ||
        (lat_deg == 0.0 && lon_deg == 0.0)) {
        rejected_invalid_gps_++;
        return false;
    }

    const int32_t lat_idx = static_cast<int32_t>(std::floor(lat_deg / grid_step_deg_));
    const int32_t lon_idx = static_cast<int32_t>(std::floor(lon_deg / grid_step_deg_));

    SpatialCell* target = nullptr;
    for (auto& c : cells_) {
        if (c.cell_lat_idx == lat_idx && c.cell_lon_idx == lon_idx) {
            target = &c;
            break;
        }
    }
    if (!target) {
        if (cells_.size() >= max_cells_) {
            cells_.erase(cells_.begin());
        }
        SpatialCell nc{};
        nc.cell_lat_idx = lat_idx;
        nc.cell_lon_idx = lon_idx;
        nc.center_lat = (static_cast<double>(lat_idx) + 0.5) * grid_step_deg_;
        nc.center_lon = (static_cast<double>(lon_idx) + 0.5) * grid_step_deg_;
        cells_.push_back(nc);
        target = &cells_.back();
    }

    target->sample_count++;
    target->sum_energy_a += std::pow(10.0, laeq_db / 10.0);
    if (std::isfinite(lzeq_db)) {
        target->sum_energy_z += std::pow(10.0, lzeq_db / 10.0);
    }
    if (laeq_db > target->max_laeq_db) target->max_laeq_db = laeq_db;
    if (laeq_db < target->min_laeq_db) target->min_laeq_db = laeq_db;
    total_accepted_++;
    return true;
}

void SoundscapeAnalyzer::upsertProfile(const RegulatoryProfile& profile) {
    for (auto& p : profiles_) {
        if (p.id == profile.id) {
            p = profile;
            return;
        }
    }
    profiles_.push_back(profile);
}

NoiseAssessmentResult SoundscapeAnalyzer::evaluateAssessment(const NoiseAssessmentInput& input) const {
    NoiseAssessmentResult res{};
    res.profile_id = input.profile_id;
    res.measured_laeq_db = input.measured_laeq_db;
    res.uncertainty_db = input.expanded_uncertainty_db;
    res.legal_compliance_claimed = false; // Never issue accredited legal compliance

    const RegulatoryProfile* prof = &profiles_.front();
    for (const auto& p : profiles_) {
        if (p.id == input.profile_id) {
            prof = &p;
            break;
        }
    }
    res.profile_id = prof->id;
    res.limit_db = input.is_night ? prof->limit_night_dba : prof->limit_day_dba;

    if (!std::isfinite(input.measured_laeq_db)) {
        res.missing_requirements.push_back("INVALID_LAEQ_MEASUREMENT");
    }
    if (!input.calibrated_verified) {
        res.missing_requirements.push_back("ACOUSTIC_CALIBRATION_UNVERIFIED");
    }
    if (!input.environmental_verified) {
        res.missing_requirements.push_back("ENVIRONMENTAL_CONDITIONS_UNVERIFIED");
    }
    if (input.measurement_duration_s < 600.0) {
        res.missing_requirements.push_back("DURATION_BELOW_SNI8427_10MIN_SLOT");
    }
    if (input.quality_flags != 0) {
        res.missing_requirements.push_back("MEASUREMENT_QUALITY_FLAGS_ACTIVE");
    }

    if (!res.missing_requirements.empty()) {
        res.outcome = AssessmentOutcome::PROTOCOL_INCOMPLETE;
        res.outcome_str = "PROTOCOL_INCOMPLETE";
        res.margin_db = std::isfinite(input.measured_laeq_db)
                            ? (res.limit_db - input.measured_laeq_db)
                            : NAN;
        return res;
    }

    // JCGM 106 / ILAC G8 guard-band screening decision rule
    const double U = std::fabs(input.expanded_uncertainty_db);
    res.margin_db = res.limit_db - input.measured_laeq_db;
    if (input.measured_laeq_db + U <= res.limit_db) {
        res.outcome = AssessmentOutcome::BELOW_LIMIT_WITH_GUARD_BAND;
        res.outcome_str = "SCREENING_BELOW_LIMIT_GUARD_BAND";
    } else if (input.measured_laeq_db - U > res.limit_db) {
        res.outcome = AssessmentOutcome::EXCEEDS_LIMIT_WITH_GUARD_BAND;
        res.outcome_str = "SCREENING_EXCEEDS_LIMIT_GUARD_BAND";
    } else {
        res.outcome = AssessmentOutcome::INDETERMINATE_UNCERTAINTY_BAND;
        res.outcome_str = "INDETERMINATE_WITHIN_UNCERTAINTY";
    }
    return res;
}

std::string SoundscapeAnalyzer::toJson() const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "{\"total_accepted\":" << total_accepted_
        << ",\"rejected_invalid_gps\":" << rejected_invalid_gps_
        << ",\"gps_fabricated\":false"
        << ",\"cells\":[";
    for (size_t i = 0; i < cells_.size(); ++i) {
        const auto& c = cells_[i];
        if (i > 0) oss << ",";
        oss << "{\"lat\":" << std::setprecision(6) << c.center_lat
            << ",\"lon\":" << c.center_lon << std::setprecision(2)
            << ",\"count\":" << c.sample_count
            << ",\"laeq\":" << c.meanLaeqDb()
            << ",\"max_laeq\":" << c.max_laeq_db
            << ",\"min_laeq\":" << c.min_laeq_db << "}";
    }
    oss << "],\"hourly_laeq\":[";
    for (int h = 0; h < 24; ++h) {
        if (h > 0) oss << ",";
        if (hourly_count_[h] > 0 && hourly_energy_a_[h] > 0.0) {
            oss << (10.0 * std::log10(hourly_energy_a_[h] / static_cast<double>(hourly_count_[h])));
        } else {
            oss << "null";
        }
    }
    oss << "],\"profiles\":[";
    for (size_t i = 0; i < profiles_.size(); ++i) {
        const auto& p = profiles_[i];
        if (i > 0) oss << ",";
        oss << "{\"id\":\"" << p.id << "\",\"name\":\"" << p.name
            << "\",\"zone\":\"" << p.zone_type
            << "\",\"limit_day_dba\":" << p.limit_day_dba
            << ",\"limit_night_dba\":" << p.limit_night_dba
            << ",\"tolerance_db\":" << p.tolerance_db
            << ",\"regulatory_verification_required\":"
            << (p.regulatory_verification_required ? "true" : "false") << "}";
    }
    oss << "]}";
    return oss.str();
}

std::string SoundscapeAnalyzer::assessmentToJson(const NoiseAssessmentResult& res) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "{\"outcome\":\"" << res.outcome_str
        << "\",\"profile_id\":\"" << res.profile_id
        << "\",\"limit_db\":" << res.limit_db
        << ",\"measured_laeq_db\":";
    if (std::isfinite(res.measured_laeq_db)) oss << res.measured_laeq_db; else oss << "null";
    oss << ",\"uncertainty_db\":" << res.uncertainty_db
        << ",\"margin_db\":";
    if (std::isfinite(res.margin_db)) oss << res.margin_db; else oss << "null";
    oss << ",\"legal_compliance_claimed\":false,\"missing_requirements\":[";
    for (size_t i = 0; i < res.missing_requirements.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "\"" << res.missing_requirements[i] << "\"";
    }
    oss << "]}";
    return oss.str();
}

} // namespace soundscape
} // namespace suara
