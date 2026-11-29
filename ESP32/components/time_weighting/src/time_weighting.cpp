#include "time_weighting.h"
#include <algorithm>
#include <limits>

namespace suara {

TimeWeightingProcessor::TimeWeightingProcessor()
    : fs_hz_(static_cast<double>(kSampleRateHz)),
      alpha_fast_(0.0),
      alpha_slow_(0.0),
      one_minus_fast_(0.0),
      one_minus_slow_(0.0),
      ms_af_(0.0), ms_as_(0.0),
      ms_cf_(0.0), ms_cs_(0.0),
      ms_zf_(0.0), ms_zs_(0.0),
      max_ms_af_(0.0),
      min_ms_af_(std::numeric_limits<double>::infinity()),
      max_ms_as_(0.0),
      min_ms_as_(std::numeric_limits<double>::infinity()),
      max_abs_pc_(0.0),
      max_abs_pz_(0.0),
      block_max_abs_pc_(0.0),
      block_max_abs_pa_(0.0),
      has_valid_sample_(false),
      has_hold_sample_(false)
{
    init(fs_hz_);
}

void TimeWeightingProcessor::init(double sample_rate_hz) {
    fs_hz_ = (sample_rate_hz > 0.0) ? sample_rate_hz : static_cast<double>(kSampleRateHz);
    alpha_fast_ = std::exp(-1.0 / (fs_hz_ * 0.125));
    alpha_slow_ = std::exp(-1.0 / (fs_hz_ * 1.000));
    one_minus_fast_ = 1.0 - alpha_fast_;
    one_minus_slow_ = 1.0 - alpha_slow_;
    reset();
}

void TimeWeightingProcessor::reset() {
    ms_af_ = 0.0;
    ms_as_ = 0.0;
    ms_cf_ = 0.0;
    ms_cs_ = 0.0;
    ms_zf_ = 0.0;
    ms_zs_ = 0.0;
    has_valid_sample_ = false;
    reset_hold_extremes();
    reset_peak_hold();
}

void TimeWeightingProcessor::reset_hold_extremes() {
    max_ms_af_ = 0.0;
    min_ms_af_ = std::numeric_limits<double>::infinity();
    max_ms_as_ = 0.0;
    min_ms_as_ = std::numeric_limits<double>::infinity();
    has_hold_sample_ = false;
}

void TimeWeightingProcessor::reset_peak_hold() {
    max_abs_pc_ = 0.0;
    max_abs_pz_ = 0.0;
    block_max_abs_pc_ = 0.0;
    block_max_abs_pa_ = 0.0;
}

void TimeWeightingProcessor::process_block(
    const double* p_z,
    const double* p_a,
    const double* p_c,
    size_t        count,
    bool          settling
) {
    if (!p_z || !p_a || !p_c || count == 0) {
        return;
    }

    double b_peak_c = 0.0;
    double b_peak_a = 0.0;

    for (size_t i = 0; i < count; ++i) {
        double pz = p_z[i];
        double pa = p_a[i];
        double pc = p_c[i];

        double pz2 = pz * pz;
        double pa2 = pa * pa;
        double pc2 = pc * pc;

        ms_af_ = alpha_fast_ * ms_af_ + one_minus_fast_ * pa2;
        ms_as_ = alpha_slow_ * ms_as_ + one_minus_slow_ * pa2;
        ms_cf_ = alpha_fast_ * ms_cf_ + one_minus_fast_ * pc2;
        ms_cs_ = alpha_slow_ * ms_cs_ + one_minus_slow_ * pc2;
        ms_zf_ = alpha_fast_ * ms_zf_ + one_minus_fast_ * pz2;
        ms_zs_ = alpha_slow_ * ms_zs_ + one_minus_slow_ * pz2;

        double abs_pc = std::fabs(pc);
        double abs_pz = std::fabs(pz);
        double abs_pa = std::fabs(pa);

        if (abs_pc > b_peak_c) b_peak_c = abs_pc;
        if (abs_pa > b_peak_a) b_peak_a = abs_pa;

        if (!settling) {
            if (ms_af_ > max_ms_af_) max_ms_af_ = ms_af_;
            if (ms_af_ > math::kMinEnergyPa2 && ms_af_ < min_ms_af_) min_ms_af_ = ms_af_;
            if (ms_as_ > max_ms_as_) max_ms_as_ = ms_as_;
            if (ms_as_ > math::kMinEnergyPa2 && ms_as_ < min_ms_as_) min_ms_as_ = ms_as_;

            if (abs_pc > max_abs_pc_) max_abs_pc_ = abs_pc;
            if (abs_pz > max_abs_pz_) max_abs_pz_ = abs_pz;
            has_hold_sample_ = true;
        }
    }

    block_max_abs_pc_ = b_peak_c;
    block_max_abs_pa_ = b_peak_a;
    has_valid_sample_ = true;
}

void TimeWeightingProcessor::process_block_f32(
    const float* p_z,
    const float* p_a,
    const float* p_c,
    size_t       count,
    bool         settling
) {
    if (!p_z || !p_a || !p_c || count == 0) {
        return;
    }

    const float af  = static_cast<float>(alpha_fast_);
    const float as  = static_cast<float>(alpha_slow_);
    const float omf = static_cast<float>(one_minus_fast_);
    const float oms = static_cast<float>(one_minus_slow_);

    float l_af = static_cast<float>(ms_af_);
    float l_as = static_cast<float>(ms_as_);
    float l_cf = static_cast<float>(ms_cf_);
    float l_cs = static_cast<float>(ms_cs_);
    float l_zf = static_cast<float>(ms_zf_);
    float l_zs = static_cast<float>(ms_zs_);

    float b_peak_c = 0.0f;
    float b_peak_a = 0.0f;
    float b_peak_z = 0.0f;
    float b_max_af = 0.0f;
    float b_min_af = std::numeric_limits<float>::infinity();
    float b_max_as = 0.0f;
    float b_min_as = std::numeric_limits<float>::infinity();

    for (size_t i = 0; i < count; ++i) {
        float pz = p_z[i];
        float pa = p_a[i];
        float pc = p_c[i];

        float pz2 = pz * pz;
        float pa2 = pa * pa;
        float pc2 = pc * pc;

        l_af = af * l_af + omf * pa2;
        l_as = as * l_as + oms * pa2;
        l_cf = af * l_cf + omf * pc2;
        l_cs = as * l_cs + oms * pc2;
        l_zf = af * l_zf + omf * pz2;
        l_zs = as * l_zs + oms * pz2;

        float abs_pc = std::fabs(pc);
        float abs_pz = std::fabs(pz);
        float abs_pa = std::fabs(pa);

        if (abs_pc > b_peak_c) b_peak_c = abs_pc;
        if (abs_pz > b_peak_z) b_peak_z = abs_pz;
        if (abs_pa > b_peak_a) b_peak_a = abs_pa;

        if (!settling) {
            if (l_af > b_max_af) b_max_af = l_af;
            if (l_af > 1.0e-30f && l_af < b_min_af) b_min_af = l_af;
            if (l_as > b_max_as) b_max_as = l_as;
            if (l_as > 1.0e-30f && l_as < b_min_as) b_min_as = l_as;
        }
    }

    ms_af_ = static_cast<double>(l_af);
    ms_as_ = static_cast<double>(l_as);
    ms_cf_ = static_cast<double>(l_cf);
    ms_cs_ = static_cast<double>(l_cs);
    ms_zf_ = static_cast<double>(l_zf);
    ms_zs_ = static_cast<double>(l_zs);

    if (!settling) {
        if (static_cast<double>(b_max_af) > max_ms_af_) max_ms_af_ = static_cast<double>(b_max_af);
        if (std::isfinite(b_min_af) && static_cast<double>(b_min_af) < min_ms_af_) min_ms_af_ = static_cast<double>(b_min_af);
        if (static_cast<double>(b_max_as) > max_ms_as_) max_ms_as_ = static_cast<double>(b_max_as);
        if (std::isfinite(b_min_as) && static_cast<double>(b_min_as) < min_ms_as_) min_ms_as_ = static_cast<double>(b_min_as);
        if (static_cast<double>(b_peak_c) > max_abs_pc_) max_abs_pc_ = static_cast<double>(b_peak_c);
        if (static_cast<double>(b_peak_z) > max_abs_pz_) max_abs_pz_ = static_cast<double>(b_peak_z);
        has_hold_sample_ = true;
    }

    block_max_abs_pc_ = static_cast<double>(b_peak_c);
    block_max_abs_pa_ = static_cast<double>(b_peak_a);
    has_valid_sample_ = true;
}

double TimeWeightingProcessor::current_laf_db() const {
    return has_valid_sample_ ? math::mean_square_pa_to_db_spl(ms_af_) : NAN;
}

double TimeWeightingProcessor::current_las_db() const {
    return has_valid_sample_ ? math::mean_square_pa_to_db_spl(ms_as_) : NAN;
}

double TimeWeightingProcessor::current_lc_peak_block_db() const {
    return has_valid_sample_ ? math::peak_pa_to_db_spl(block_max_abs_pc_) : NAN;
}

TimeWeightingSnapshot TimeWeightingProcessor::snapshot(
    double ref_laeq_1s_db,
    double ref_lceq_1s_db
) const {
    TimeWeightingSnapshot s{};
    s.valid = has_valid_sample_;
    if (!has_valid_sample_) {
        s.laf_db = s.las_db = s.lcf_db = s.lcs_db = s.lzf_db = s.lzs_db = NAN;
        s.laf_max_db = s.laf_min_db = s.las_max_db = s.las_min_db = NAN;
        s.lc_peak_db = s.lz_peak_db = s.crest_factor_a_db = s.crest_factor_c_db = NAN;
        return s;
    }

    s.laf_db = math::mean_square_pa_to_db_spl(ms_af_);
    s.las_db = math::mean_square_pa_to_db_spl(ms_as_);
    s.lcf_db = math::mean_square_pa_to_db_spl(ms_cf_);
    s.lcs_db = math::mean_square_pa_to_db_spl(ms_cs_);
    s.lzf_db = math::mean_square_pa_to_db_spl(ms_zf_);
    s.lzs_db = math::mean_square_pa_to_db_spl(ms_zs_);

    if (has_hold_sample_) {
        s.laf_max_db = math::mean_square_pa_to_db_spl(max_ms_af_);
        s.laf_min_db = std::isfinite(min_ms_af_) ? math::mean_square_pa_to_db_spl(min_ms_af_) : NAN;
        s.las_max_db = math::mean_square_pa_to_db_spl(max_ms_as_);
        s.las_min_db = std::isfinite(min_ms_as_) ? math::mean_square_pa_to_db_spl(min_ms_as_) : NAN;
        s.lc_peak_db = math::peak_pa_to_db_spl(max_abs_pc_);
        s.lz_peak_db = math::peak_pa_to_db_spl(max_abs_pz_);
    } else {
        s.laf_max_db = s.laf_min_db = s.las_max_db = s.las_min_db = NAN;
        s.lc_peak_db = s.lz_peak_db = NAN;
    }

    double block_pa_peak = math::peak_pa_to_db_spl(block_max_abs_pa_);
    double block_pc_peak = math::peak_pa_to_db_spl(block_max_abs_pc_);
    s.crest_factor_a_db = (std::isfinite(block_pa_peak) && std::isfinite(ref_laeq_1s_db))
                              ? (block_pa_peak - ref_laeq_1s_db)
                              : NAN;
    s.crest_factor_c_db = (std::isfinite(block_pc_peak) && std::isfinite(ref_lceq_1s_db))
                              ? (block_pc_peak - ref_lceq_1s_db)
                              : NAN;
    return s;
}

} // namespace suara
