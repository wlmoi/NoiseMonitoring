#include "exposure_analysis.h"
#include <algorithm>
#include <cstring>

namespace suara {

namespace {
static constexpr double kIntervalTargetSec[6] = {
    1.0, 10.0, 60.0, 900.0, 3600.0, 0.0
};
} // namespace

ExposureAnalyzer::ExposureAnalyzer()
    : fs_hz_(static_cast<double>(kSampleRateHz)),
      mode_(IntegrationMode::ROLLING),
      head_sub1s_(0), filled_sub1s_(0),
      head_10s_(0), filled_10s_(0),
      head_60s_(0), filled_60s_(0),
      head_15m_(0), filled_15m_(0),
      head_1h_(0), filled_1h_(0)
{
    init(fs_hz_);
}

void ExposureAnalyzer::init(double sample_rate_hz) {
    fs_hz_ = (sample_rate_hz > 0.0) ? sample_rate_hz : static_cast<double>(kSampleRateHz);
    reset();
}

void ExposureAnalyzer::clear_bucket(EnergyBucket& b) {
    b.sum_pa2 = 0.0;
    b.sum_pz2 = 0.0;
    b.sum_pc2 = 0.0;
    b.valid_samples = 0;
    b.expected_samples = 0;
}

void ExposureAnalyzer::add_bucket(EnergyBucket& dst, const EnergyBucket& src) {
    dst.sum_pa2 += src.sum_pa2;
    dst.sum_pz2 += src.sum_pz2;
    dst.sum_pc2 += src.sum_pc2;
    dst.valid_samples += src.valid_samples;
    dst.expected_samples += src.expected_samples;
}

void ExposureAnalyzer::reset() {
    std::memset(ring_sub1s_, 0, sizeof(ring_sub1s_));
    std::memset(ring_10s_, 0, sizeof(ring_10s_));
    std::memset(ring_60s_, 0, sizeof(ring_60s_));
    std::memset(ring_15m_, 0, sizeof(ring_15m_));
    std::memset(ring_1h_, 0, sizeof(ring_1h_));
    head_sub1s_ = filled_sub1s_ = 0;
    head_10s_ = filled_10s_ = 0;
    head_60s_ = filled_60s_ = 0;
    head_15m_ = filled_15m_ = 0;
    head_1h_ = filled_1h_ = 0;

    clear_bucket(cur_1s_);
    clear_bucket(cur_10s_);
    clear_bucket(cur_60s_);
    clear_bucket(session_);
    clear_bucket(day_acc_);
    clear_bucket(evening_acc_);
    clear_bucket(night_acc_);

    for (size_t i = 0; i < 5; ++i) {
        fixed_[i].target_s = kIntervalTargetSec[i];
        fixed_[i].target_samples = static_cast<uint64_t>(std::llround(kIntervalTargetSec[i] * fs_hz_));
        clear_bucket(fixed_[i].current);
        clear_bucket(fixed_[i].last_completed);
        fixed_[i].has_completed = false;
    }
}

void ExposureAnalyzer::advance_fixed(FixedAccumulator& acc, const EnergyBucket& inc) {
    add_bucket(acc.current, inc);
    if (acc.current.expected_samples >= acc.target_samples) {
        acc.last_completed = acc.current;
        acc.has_completed = true;
        clear_bucket(acc.current);
    }
}

void ExposureAnalyzer::commit_1s_bucket() {
    ring_10s_[head_10s_] = cur_1s_;
    head_10s_ = (head_10s_ + 1) % k10sSlots;
    if (filled_10s_ < k10sSlots) ++filled_10s_;

    ring_60s_[head_60s_] = cur_1s_;
    head_60s_ = (head_60s_ + 1) % k60sSlots;
    if (filled_60s_ < k60sSlots) ++filled_60s_;

    add_bucket(cur_10s_, cur_1s_);
    add_bucket(cur_60s_, cur_1s_);
    clear_bucket(cur_1s_);

    uint64_t ten_s_samps = static_cast<uint64_t>(std::llround(10.0 * fs_hz_));
    if (cur_10s_.expected_samples >= ten_s_samps) {
        commit_10s_bucket();
    }
    uint64_t sixty_s_samps = static_cast<uint64_t>(std::llround(60.0 * fs_hz_));
    if (cur_60s_.expected_samples >= sixty_s_samps) {
        commit_60s_bucket();
    }
}

void ExposureAnalyzer::commit_10s_bucket() {
    ring_15m_[head_15m_] = cur_10s_;
    head_15m_ = (head_15m_ + 1) % k15mSlots;
    if (filled_15m_ < k15mSlots) ++filled_15m_;
    clear_bucket(cur_10s_);
}

void ExposureAnalyzer::commit_60s_bucket() {
    ring_1h_[head_1h_] = cur_60s_;
    head_1h_ = (head_1h_ + 1) % k1hSlots;
    if (filled_1h_ < k1hSlots) ++filled_1h_;
    clear_bucket(cur_60s_);
}

void ExposureAnalyzer::process_block(
    const double* p_z,
    const double* p_a,
    const double* p_c,
    size_t        count,
    uint64_t      dropped_in_gap,
    bool          settling,
    int           local_hour_0_23
) {
    if (!p_z || !p_a || !p_c || count == 0 || settling) {
        return;
    }

    double sum_pz2 = 0.0;
    double sum_pa2 = 0.0;
    double sum_pc2 = 0.0;
    for (size_t i = 0; i < count; ++i) {
        sum_pz2 += p_z[i] * p_z[i];
        sum_pa2 += p_a[i] * p_a[i];
        sum_pc2 += p_c[i] * p_c[i];
    }

    EnergyBucket inc;
    inc.sum_pa2 = sum_pa2;
    inc.sum_pz2 = sum_pz2;
    inc.sum_pc2 = sum_pc2;
    inc.valid_samples = static_cast<uint64_t>(count);
    inc.expected_samples = static_cast<uint64_t>(count) + dropped_in_gap;

    // 1. Sub-1s rolling ring
    ring_sub1s_[head_sub1s_] = inc;
    head_sub1s_ = (head_sub1s_ + 1) % kSub1sSlots;
    if (filled_sub1s_ < kSub1sSlots) ++filled_sub1s_;

    // 2. Hierarchical 1s -> 10s / 60s -> 15m / 1h rolling rings
    add_bucket(cur_1s_, inc);
    uint64_t one_s_samps = static_cast<uint64_t>(std::llround(fs_hz_));
    if (cur_1s_.expected_samples >= one_s_samps) {
        commit_1s_bucket();
    }

    // 3. Session accumulator
    add_bucket(session_, inc);

    // 4. Fixed non-overlapping accumulators
    for (size_t i = 0; i < 5; ++i) {
        advance_fixed(fixed_[i], inc);
    }

    // 5. Environmental Lday / Levening / Lnight (only when wall clock is valid)
    if (local_hour_0_23 >= 0 && local_hour_0_23 < 24) {
        if (local_hour_0_23 >= 7 && local_hour_0_23 < 19) {
            add_bucket(day_acc_, inc);
        } else if (local_hour_0_23 >= 19 && local_hour_0_23 < 23) {
            add_bucket(evening_acc_, inc);
        } else {
            add_bucket(night_acc_, inc);
        }
    }
}

void ExposureAnalyzer::process_block_f32(
    const float* p_z,
    const float* p_a,
    const float* p_c,
    size_t       count,
    uint64_t     dropped_in_gap,
    bool         settling,
    int          local_hour_0_23
) {
    if (!p_z || !p_a || !p_c || count == 0 || settling) {
        return;
    }

    // Hardware float32 inner-loop block energy accumulation -> double-precision EnergyBucket!
    float sum_pz2 = 0.0f;
    float sum_pa2 = 0.0f;
    float sum_pc2 = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        float pz = p_z[i];
        float pa = p_a[i];
        float pc = p_c[i];
        sum_pz2 += pz * pz;
        sum_pa2 += pa * pa;
        sum_pc2 += pc * pc;
    }

    EnergyBucket inc;
    inc.sum_pa2 = static_cast<double>(sum_pa2);
    inc.sum_pz2 = static_cast<double>(sum_pz2);
    inc.sum_pc2 = static_cast<double>(sum_pc2);
    inc.valid_samples = static_cast<uint64_t>(count);
    inc.expected_samples = static_cast<uint64_t>(count) + dropped_in_gap;

    ring_sub1s_[head_sub1s_] = inc;
    head_sub1s_ = (head_sub1s_ + 1) % kSub1sSlots;
    if (filled_sub1s_ < kSub1sSlots) ++filled_sub1s_;

    add_bucket(cur_1s_, inc);
    uint64_t one_s_samps = static_cast<uint64_t>(std::llround(fs_hz_));
    if (cur_1s_.expected_samples >= one_s_samps) {
        commit_1s_bucket();
    }

    add_bucket(session_, inc);

    for (size_t i = 0; i < 5; ++i) {
        advance_fixed(fixed_[i], inc);
    }

    if (local_hour_0_23 >= 0 && local_hour_0_23 < 24) {
        if (local_hour_0_23 >= 7 && local_hour_0_23 < 19) {
            add_bucket(day_acc_, inc);
        } else if (local_hour_0_23 >= 19 && local_hour_0_23 < 23) {
            add_bucket(evening_acc_, inc);
        } else {
            add_bucket(night_acc_, inc);
        }
    }
}

IntervalLeq ExposureAnalyzer::make_interval_leq(
    IntervalId          id,
    IntegrationMode     mode,
    double              target_s,
    const EnergyBucket& b
) const {
    IntervalLeq out{};
    out.id = id;
    out.mode = mode;
    out.target_duration_s = target_s;
    out.valid_samples = b.valid_samples;
    out.expected_samples = b.expected_samples;
    out.elapsed_s = static_cast<double>(b.expected_samples) / fs_hz_;
    out.coverage_ratio = (b.expected_samples > 0)
                             ? (static_cast<double>(b.valid_samples) / static_cast<double>(b.expected_samples))
                             : 0.0;
    out.complete = (target_s <= 0.0) ? (b.valid_samples > 0) : (out.elapsed_s >= target_s * 0.99);
    out.valid = (b.valid_samples > 0);

    if (!out.valid) {
        out.laeq_db = NAN;
        out.lzeq_db = NAN;
        out.lceq_db = NAN;
        out.lae_db  = NAN;
        return out;
    }

    double inv_n = 1.0 / static_cast<double>(b.valid_samples);
    out.laeq_db = math::mean_square_pa_to_db_spl(b.sum_pa2 * inv_n);
    out.lzeq_db = math::mean_square_pa_to_db_spl(b.sum_pz2 * inv_n);
    out.lceq_db = math::mean_square_pa_to_db_spl(b.sum_pc2 * inv_n);
    out.lae_db  = math::exposure_pa2s_to_db(b.sum_pa2 / fs_hz_);
    return out;
}

IntervalLeq ExposureAnalyzer::interval_snapshot(IntervalId id, IntegrationMode mode) const {
    size_t idx = static_cast<size_t>(id);
    if (id == IntervalId::INT_SESSION || idx >= 5) {
        return make_interval_leq(IntervalId::INT_SESSION, mode, 0.0, session_);
    }

    if (mode == IntegrationMode::FIXED) {
        const FixedAccumulator& fa = fixed_[idx];
        // Return last completed non-overlapping window once available; otherwise live partial window
        const EnergyBucket& src = fa.has_completed ? fa.last_completed : fa.current;
        return make_interval_leq(id, mode, fa.target_s, src);
    }

    // Rolling mode
    EnergyBucket agg{};
    clear_bucket(agg);

    switch (id) {
        case IntervalId::INT_1S:
            for (size_t i = 0; i < filled_sub1s_; ++i) add_bucket(agg, ring_sub1s_[i]);
            break;
        case IntervalId::INT_10S:
            add_bucket(agg, cur_1s_);
            for (size_t i = 0; i < filled_10s_; ++i) add_bucket(agg, ring_10s_[i]);
            break;
        case IntervalId::INT_60S:
            add_bucket(agg, cur_1s_);
            for (size_t i = 0; i < filled_60s_; ++i) add_bucket(agg, ring_60s_[i]);
            break;
        case IntervalId::INT_15M:
            add_bucket(agg, cur_10s_);
            add_bucket(agg, cur_1s_);
            for (size_t i = 0; i < filled_15m_; ++i) add_bucket(agg, ring_15m_[i]);
            break;
        case IntervalId::INT_1H:
            add_bucket(agg, cur_60s_);
            add_bucket(agg, cur_1s_);
            for (size_t i = 0; i < filled_1h_; ++i) add_bucket(agg, ring_1h_[i]);
            break;
        default:
            agg = session_;
            break;
    }

    return make_interval_leq(id, mode, kIntervalTargetSec[idx], agg);
}

EnvironmentalExposureSnapshot ExposureAnalyzer::environmental_snapshot() const {
    EnvironmentalExposureSnapshot env{};
    auto period_laeq = [](const EnergyBucket& b) -> double {
        if (b.valid_samples == 0) return NAN;
        return math::mean_square_pa_to_db_spl(b.sum_pa2 / static_cast<double>(b.valid_samples));
    };

    env.lday_db = period_laeq(day_acc_);
    env.levening_db = period_laeq(evening_acc_);
    env.lnight_db = period_laeq(night_acc_);

    // Nominal period lengths: Day 12h (43200s), Evening 4h (14400s), Night 8h (28800s)
    env.day_coverage_ratio = std::min(1.0, (static_cast<double>(day_acc_.valid_samples) / fs_hz_) / 43200.0);
    env.evening_coverage_ratio = std::min(1.0, (static_cast<double>(evening_acc_.valid_samples) / fs_hz_) / 14400.0);
    env.night_coverage_ratio = std::min(1.0, (static_cast<double>(night_acc_.valid_samples) / fs_hz_) / 28800.0);

    // Require all three periods present with >= 75% coverage for qualified Lden
    bool all_finite = std::isfinite(env.lday_db) && std::isfinite(env.levening_db) && std::isfinite(env.lnight_db);
    env.lden_valid = all_finite &&
                     (env.day_coverage_ratio >= 0.75) &&
                     (env.evening_coverage_ratio >= 0.75) &&
                     (env.night_coverage_ratio >= 0.75);

    if (all_finite) {
        double term = (12.0 * std::pow(10.0, env.lday_db / 10.0) +
                        4.0 * std::pow(10.0, (env.levening_db + 5.0) / 10.0) +
                        8.0 * std::pow(10.0, (env.lnight_db + 10.0) / 10.0)) / 24.0;
        env.lden_db = 10.0 * std::log10(term);
    } else {
        env.lden_db = NAN;
    }

    IntervalLeq int60 = interval_snapshot(IntervalId::INT_60S, mode_);
    env.lf_indicator_db = (std::isfinite(int60.lceq_db) && std::isfinite(int60.laeq_db))
                              ? (int60.lceq_db - int60.laeq_db)
                              : NAN;
    return env;
}

} // namespace suara
