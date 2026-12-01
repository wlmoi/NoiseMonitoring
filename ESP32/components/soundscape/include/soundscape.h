#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace suara {
namespace soundscape {

// Local spatial-cell energy-domain aggregation (strictly GPS-gated; NEVER fabricates coordinates)
struct SpatialCell {
    int32_t cell_lat_idx = 0;
    int32_t cell_lon_idx = 0;
    double center_lat = 0.0;
    double center_lon = 0.0;
    uint64_t sample_count = 0;
    double sum_energy_a = 0.0; // sum of 10^(LAeq / 10)
    double sum_energy_z = 0.0;
    double max_laeq_db = -1e9;
    double min_laeq_db = 1e9;

    double meanLaeqDb() const;
    double meanLzeqDb() const;
};

struct RegulatoryProfile {
    std::string id;
    std::string name;
    std::string zone_type;
    double limit_day_dba = 55.0;
    double limit_night_dba = 55.0;
    double tolerance_db = 3.0;
    bool regulatory_verification_required = true;
};

enum class AssessmentOutcome : uint8_t {
    PROTOCOL_INCOMPLETE = 0, // Never issue legal compliance when protocol/cal/env incomplete
    BELOW_LIMIT_WITH_GUARD_BAND = 1,
    INDETERMINATE_UNCERTAINTY_BAND = 2,
    EXCEEDS_LIMIT_WITH_GUARD_BAND = 3,
};

struct NoiseAssessmentInput {
    std::string profile_id = "KEP48_RESIDENTIAL";
    double measured_laeq_db = 0.0;
    double expanded_uncertainty_db = 2.0; // k=2
    double measurement_duration_s = 0.0;
    bool calibrated_verified = false;
    bool environmental_verified = false;
    bool is_night = false;
    uint32_t quality_flags = 0;
};

struct NoiseAssessmentResult {
    AssessmentOutcome outcome = AssessmentOutcome::PROTOCOL_INCOMPLETE;
    std::string outcome_str = "PROTOCOL_INCOMPLETE";
    std::string profile_id;
    double limit_db = 55.0;
    double measured_laeq_db = 0.0;
    double uncertainty_db = 2.0;
    double margin_db = 0.0;
    bool legal_compliance_claimed = false; // Always false for unaccredited field screening
    std::vector<std::string> missing_requirements;
};

class SoundscapeAnalyzer {
public:
    // Default grid cell size ~0.0005 deg (~55 m)
    explicit SoundscapeAnalyzer(double grid_step_deg = 0.0005, size_t max_cells = 64);

    // Add a GPS-tagged observation. Returns false if GPS invalid or LAeq non-finite (NEVER fabricates GPS).
    bool addObservation(bool gps_valid, double lat_deg, double lon_deg,
                        double laeq_db, double lzeq_db, uint8_t hour_of_day = 12);

    void reset();

    const std::vector<SpatialCell>& cells() const { return cells_; }
    uint64_t rejectedInvalidGps() const { return rejected_invalid_gps_; }
    uint64_t totalAccepted() const { return total_accepted_; }

    // Evaluate Indonesian SNI 8427 / KEP-48/MENLH/11/1996 screening assessment with guardrails
    NoiseAssessmentResult evaluateAssessment(const NoiseAssessmentInput& input) const;

    const std::vector<RegulatoryProfile>& profiles() const { return profiles_; }
    void upsertProfile(const RegulatoryProfile& profile);

    std::string toJson() const;
    static std::string assessmentToJson(const NoiseAssessmentResult& res);

private:
    double grid_step_deg_;
    size_t max_cells_;
    std::vector<SpatialCell> cells_;
    uint64_t rejected_invalid_gps_ = 0;
    uint64_t total_accepted_ = 0;
    double hourly_energy_a_[24] = {};
    uint64_t hourly_count_[24] = {};
    std::vector<RegulatoryProfile> profiles_;
};

} // namespace soundscape
} // namespace suara
