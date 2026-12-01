#ifndef SUARA_EXPOSURE_ANALYSIS_H
#define SUARA_EXPOSURE_ANALYSIS_H

#include "suara_common_types.h"
#include "acoustic_math.h"

namespace suara {

// ============================================================================
// Multi-Interval Double-Precision Leq / LAE & Environmental Exposure Engine
// ============================================================================
// - Exact double-precision energy accumulators:
//     Leq = 10 * log10( sum(p^2) / (N_valid * p0^2) )
//     LAE = 10 * log10( sum(p_A^2) * (1 / fs) / (p0^2 * 1s) )
// - Supports BOTH ROLLING and FIXED non-overlapping integration for:
//     1s, 10s, 60s, 15min, 1h, and Session
// - Tracks sample coverage (valid_samples / expected_samples) so missing
//   samples or gaps are explicitly surfaced and never silently interpolated.
// - Tracks environmental Lday (07-19), Levening (19-23), Lnight (23-07), and
//   Lden with coverage qualification + LF indicator (LCeq - LAeq).
// ============================================================================
class ExposureAnalyzer {
public:
    ExposureAnalyzer();

    void init(double sample_rate_hz = static_cast<double>(kSampleRateHz));
    void reset();

    void set_integration_mode(IntegrationMode mode) { mode_ = mode; }
    IntegrationMode integration_mode() const { return mode_; }

    // Process one block of calibrated Z, A, and C pressures [Pa]
    // dropped_in_gap: number of lost samples before/during this block
    // local_hour_0_23: -1 if wall-clock time is unsynchronized
    void process_block(
        const double* p_z,
        const double* p_a,
        const double* p_c,
        size_t        count,
        uint64_t      dropped_in_gap,
        bool          settling,
        int           local_hour_0_23 = -1
    );

    // Hardware-FPU float32 block accumulation -> double-precision long-term Leq accumulators
    void process_block_f32(
        const float* p_z,
        const float* p_a,
        const float* p_c,
        size_t       count,
        uint64_t     dropped_in_gap,
        bool         settling,
        int          local_hour_0_23 = -1
    );

    IntervalLeq interval_snapshot(IntervalId id, IntegrationMode mode) const;
    IntervalLeq interval_snapshot(IntervalId id) const { return interval_snapshot(id, mode_); }

    EnvironmentalExposureSnapshot environmental_snapshot() const;

private:
    struct EnergyBucket {
        double   sum_pa2;
        double   sum_pz2;
        double   sum_pc2;
        uint64_t valid_samples;
        uint64_t expected_samples;
    };

    struct FixedAccumulator {
        double       target_s;
        uint64_t     target_samples;
        EnergyBucket current;
        EnergyBucket last_completed;
        bool         has_completed;
    };

    static void add_bucket(EnergyBucket& dst, const EnergyBucket& src);
    static void clear_bucket(EnergyBucket& b);
    IntervalLeq make_interval_leq(IntervalId id, IntegrationMode mode,
                                  double target_s, const EnergyBucket& b) const;

    void advance_fixed(FixedAccumulator& acc, const EnergyBucket& inc);
    void commit_1s_bucket();
    void commit_10s_bucket();
    void commit_60s_bucket();

    double          fs_hz_;
    IntegrationMode mode_;

    // Rolling ring buffers
    static constexpr size_t kSub1sSlots = 94;  // ~1.0 s of 512-sample blocks
    static constexpr size_t k10sSlots   = 10;  // 10 x 1s
    static constexpr size_t k60sSlots   = 60;  // 60 x 1s
    static constexpr size_t k15mSlots   = 90;  // 90 x 10s
    static constexpr size_t k1hSlots    = 60;  // 60 x 60s

    EnergyBucket ring_sub1s_[kSub1sSlots];
    size_t       head_sub1s_, filled_sub1s_;

    EnergyBucket cur_1s_;
    EnergyBucket ring_10s_[k10sSlots];
    size_t       head_10s_, filled_10s_;

    EnergyBucket ring_60s_[k60sSlots];
    size_t       head_60s_, filled_60s_;

    EnergyBucket cur_10s_;
    EnergyBucket ring_15m_[k15mSlots];
    size_t       head_15m_, filled_15m_;

    EnergyBucket cur_60s_;
    EnergyBucket ring_1h_[k1hSlots];
    size_t       head_1h_, filled_1h_;

    EnergyBucket session_;

    // Fixed non-overlapping accumulators for 1s, 10s, 60s, 15m, 1h
    FixedAccumulator fixed_[5];

    // Environmental Day / Evening / Night accumulators
    EnergyBucket day_acc_;
    EnergyBucket evening_acc_;
    EnergyBucket night_acc_;
};

} // namespace suara

#endif // SUARA_EXPOSURE_ANALYSIS_H
