#ifndef SUARA_STATISTICAL_ACOUSTICS_H
#define SUARA_STATISTICAL_ACOUSTICS_H

#include "suara_common_types.h"

namespace suara {

// ============================================================================
// Bounded-Memory Statistical Acoustics Analyzer (0.1 dB Histogram)
// ============================================================================
// - Range: 0.0 dB to 140.0 dB in 0.1 dB bins (1401 uint32_t bins = 5,604 bytes!)
// - Computes exceedance levels Ln (level exceeded n% of time):
//     LA10 >= LA50 >= LA90 >= LA95
// - Configurable arbitrary exceedance percentile via percentile_exceeded(pct)
// - Online mean and standard deviation (Welford's algorithm)
// - Flags insufficient duration cleanly (never emits fake percentiles on empty data)
// ============================================================================
class StatisticalAcoustics {
public:
    static constexpr double kMinDb       = 0.0;
    static constexpr double kMaxDb       = 140.0;
    static constexpr double kBinWidthDb  = 0.1;
    static constexpr size_t kBinCount    = 1401; // 0.0 .. 140.0 inclusive

    StatisticalAcoustics();

    void reset();
    void set_min_sufficient_duration_s(double seconds);

    // Push a valid instantaneous level sample (e.g., LAF every 100 ms or per block)
    void push_sample(double level_db, double dt_seconds);

    // Level exceeded `exceedance_percent` of the time (e.g., 10.0 -> L10, 90.0 -> L90)
    double percentile_exceeded(double exceedance_percent) const;

    StatisticalSnapshot snapshot() const;

    const uint32_t* histogram_bins() const { return bins_; }
    static size_t bin_count() { return kBinCount; }

private:
    uint32_t bins_[kBinCount];
    uint32_t total_count_;
    double   total_duration_s_;
    double   min_sufficient_duration_s_;
    double   mean_db_;
    double   m2_sum_;
};

} // namespace suara

#endif // SUARA_STATISTICAL_ACOUSTICS_H
