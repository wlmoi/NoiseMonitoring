#include "statistical_acoustics.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace suara {

StatisticalAcoustics::StatisticalAcoustics()
    : total_count_(0),
      total_duration_s_(0.0),
      min_sufficient_duration_s_(60.0),
      mean_db_(0.0),
      m2_sum_(0.0)
{
    reset();
}

void StatisticalAcoustics::reset() {
    std::memset(bins_, 0, sizeof(bins_));
    total_count_ = 0;
    total_duration_s_ = 0.0;
    mean_db_ = 0.0;
    m2_sum_ = 0.0;
}

void StatisticalAcoustics::set_min_sufficient_duration_s(double seconds) {
    min_sufficient_duration_s_ = std::max(1.0, seconds);
}

void StatisticalAcoustics::push_sample(double level_db, double dt_seconds) {
    if (!std::isfinite(level_db) || dt_seconds <= 0.0) {
        return;
    }

    double clamped = std::max(kMinDb, std::min(kMaxDb, level_db));
    size_t idx = static_cast<size_t>(std::llround((clamped - kMinDb) / kBinWidthDb));
    if (idx >= kBinCount) {
        idx = kBinCount - 1;
    }
    ++bins_[idx];
    ++total_count_;
    total_duration_s_ += dt_seconds;

    // Welford online mean & variance
    double delta = level_db - mean_db_;
    mean_db_ += delta / static_cast<double>(total_count_);
    double delta2 = level_db - mean_db_;
    m2_sum_ += delta * delta2;
}

double StatisticalAcoustics::percentile_exceeded(double exceedance_percent) const {
    if (total_count_ == 0) {
        return NAN;
    }
    double p = std::max(0.0, std::min(100.0, exceedance_percent));
    // Exceedance level Ln = cumulative distribution level at (100 - n)%
    double cdf_frac = (100.0 - p) * 0.01;
    double target_rank = cdf_frac * static_cast<double>(total_count_);

    uint32_t cum = 0;
    for (size_t i = 0; i < kBinCount; ++i) {
        uint32_t c = bins_[i];
        if (c == 0) continue;
        uint32_t next_cum = cum + c;
        if (static_cast<double>(next_cum) >= target_rank) {
            // Linear sub-bin interpolation within the 0.1 dB bin
            double frac_in_bin = (c > 0) ? ((target_rank - static_cast<double>(cum)) / static_cast<double>(c)) : 0.0;
            frac_in_bin = std::max(0.0, std::min(1.0, frac_in_bin));
            double bin_low = kMinDb + (static_cast<double>(i) - 0.5) * kBinWidthDb;
            double val = bin_low + frac_in_bin * kBinWidthDb;
            return std::max(kMinDb, std::min(kMaxDb, val));
        }
        cum = next_cum;
    }
    return kMaxDb;
}

StatisticalSnapshot StatisticalAcoustics::snapshot() const {
    StatisticalSnapshot s{};
    s.sample_count = total_count_;
    s.duration_s = total_duration_s_;
    s.sufficient_duration = (total_duration_s_ >= min_sufficient_duration_s_);
    s.valid = (total_count_ > 0);
    if (!s.valid) {
        s.la10_db = s.la50_db = s.la90_db = s.la95_db = NAN;
        s.mean_db = s.std_dev_db = NAN;
        return s;
    }
    s.la10_db = percentile_exceeded(10.0);
    s.la50_db = percentile_exceeded(50.0);
    s.la90_db = percentile_exceeded(90.0);
    s.la95_db = percentile_exceeded(95.0);
    s.mean_db = mean_db_;
    s.std_dev_db = (total_count_ > 1) ? std::sqrt(m2_sum_ / static_cast<double>(total_count_ - 1)) : 0.0;
    return s;
}

} // namespace suara
