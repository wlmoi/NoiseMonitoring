#include "waveform.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace suara {

WaveformCapture::WaveformCapture()
    : fs_hz_(static_cast<double>(kSampleRateHz)),
      tap_(WaveformTap::CALIBRATED_PA),
      timebase_ms_(10000.0),
      trigger_enabled_(false),
      trigger_level_(0.0f),
      triggered_(false),
      frozen_(false),
      fine_head_(0),
      fine_filled_(0),
      coarse_head_(0),
      coarse_filled_(0),
      cur_min_(0.0f),
      cur_max_(0.0f),
      cur_sum_sq_(0.0),
      cur_cnt_(0),
      cur_clip_(false),
      cur_gap_(false),
      prev_sample_(0.0f)
{
    reset();
}

void WaveformCapture::init(double sample_rate_hz) {
    fs_hz_ = (sample_rate_hz > 0.0) ? sample_rate_hz : static_cast<double>(kSampleRateHz);
    reset();
}

void WaveformCapture::reset() {
    std::memset(fine_ring_, 0, sizeof(fine_ring_));
    std::memset(fine_flags_, 0, sizeof(fine_flags_));
    std::memset(coarse_ring_, 0, sizeof(coarse_ring_));
    std::memset(&frozen_snapshot_, 0, sizeof(frozen_snapshot_));
    fine_head_ = 0;
    fine_filled_ = 0;
    coarse_head_ = 0;
    coarse_filled_ = 0;
    cur_min_ = 0.0f;
    cur_max_ = 0.0f;
    cur_sum_sq_ = 0.0;
    cur_cnt_ = 0;
    cur_clip_ = false;
    cur_gap_ = false;
    prev_sample_ = 0.0f;
    triggered_ = false;
}

void WaveformCapture::set_tap(WaveformTap tap) {
    if (tap != tap_) {
        tap_ = tap;
        reset();
    }
}

void WaveformCapture::set_timebase_ms(double timebase_ms) {
    timebase_ms_ = std::max(10.0, std::min(10000.0, timebase_ms));
}

void WaveformCapture::set_trigger(bool enabled, float level) {
    trigger_enabled_ = enabled;
    trigger_level_ = level;
    triggered_ = false;
}

void WaveformCapture::set_frozen(bool frozen) {
    if (frozen && !frozen_) {
        frozen_snapshot_ = snapshot(256);
        frozen_snapshot_.frozen = true;
    }
    frozen_ = frozen;
}

const double* WaveformCapture::select_signal(
    const double* raw_norm,
    const double* p_z,
    const double* p_a,
    const double* p_c
) const {
    switch (tap_) {
        case WaveformTap::RAW_PCM:       return raw_norm ? raw_norm : p_z;
        case WaveformTap::CALIBRATED_PA: return p_z;
        case WaveformTap::A_WEIGHTED:    return p_a ? p_a : p_z;
        case WaveformTap::C_WEIGHTED:    return p_c ? p_c : p_z;
    }
    return p_z;
}

void WaveformCapture::push_block(
    const double* raw_norm,
    const double* p_z,
    const double* p_a,
    const double* p_c,
    size_t        count,
    bool          clipped_in_block,
    bool          gap_before_block
) {
    const double* sig = select_signal(raw_norm, p_z, p_a, p_c);
    if (!sig || count == 0) {
        return;
    }

    for (size_t i = 0; i < count; ++i) {
        float x = static_cast<float>(sig[i]);
        bool gap_here = (i == 0 && gap_before_block);
        bool clip_here = clipped_in_block && (tap_ == WaveformTap::RAW_PCM ? std::fabs(x) >= 0.998f : true);

        if (trigger_enabled_ && prev_sample_ < trigger_level_ && x >= trigger_level_) {
            triggered_ = true;
        }
        prev_sample_ = x;

        fine_ring_[fine_head_] = x;
        fine_flags_[fine_head_] = static_cast<uint8_t>((clip_here ? 1u : 0u) | (gap_here ? 2u : 0u));
        fine_head_ = (fine_head_ + 1) % kFineRingLen;
        if (fine_filled_ < kFineRingLen) {
            ++fine_filled_;
        }

        if (cur_cnt_ == 0) {
            cur_min_ = x;
            cur_max_ = x;
            cur_sum_sq_ = static_cast<double>(x) * static_cast<double>(x);
            cur_clip_ = clip_here;
            cur_gap_ = gap_here;
        } else {
            if (x < cur_min_) cur_min_ = x;
            if (x > cur_max_) cur_max_ = x;
            cur_sum_sq_ += static_cast<double>(x) * static_cast<double>(x);
            cur_clip_ = cur_clip_ || clip_here;
            cur_gap_ = cur_gap_ || gap_here;
        }
        ++cur_cnt_;

        if (cur_cnt_ >= kCoarseBucketSamps) {
            WaveformEnvelopePoint pt;
            pt.min_val = cur_min_;
            pt.max_val = cur_max_;
            pt.rms_val = static_cast<float>(std::sqrt(cur_sum_sq_ / static_cast<double>(cur_cnt_)));
            pt.clipped = cur_clip_;
            pt.gap = cur_gap_;

            coarse_ring_[coarse_head_] = pt;
            coarse_head_ = (coarse_head_ + 1) % kCoarseRingLen;
            if (coarse_filled_ < kCoarseRingLen) {
                ++coarse_filled_;
            }
            cur_cnt_ = 0;
        }
    }
}

void WaveformCapture::push_block_f32(
    const float* raw_norm,
    const float* p_z,
    const float* p_a,
    const float* p_c,
    size_t       count,
    bool         clipped_in_block,
    bool         gap_before_block
) {
    const float* sig = p_z;
    switch (tap_) {
        case WaveformTap::RAW_PCM:       sig = raw_norm ? raw_norm : p_z; break;
        case WaveformTap::CALIBRATED_PA: sig = p_z; break;
        case WaveformTap::A_WEIGHTED:    sig = p_a ? p_a : p_z; break;
        case WaveformTap::C_WEIGHTED:    sig = p_c ? p_c : p_z; break;
    }
    if (!sig || count == 0) {
        return;
    }

    float local_sq = static_cast<float>(cur_sum_sq_);
    for (size_t i = 0; i < count; ++i) {
        float x = sig[i];
        bool gap_here = (i == 0 && gap_before_block);
        bool clip_here = clipped_in_block && (tap_ == WaveformTap::RAW_PCM ? std::fabs(x) >= 0.998f : true);

        if (trigger_enabled_ && prev_sample_ < trigger_level_ && x >= trigger_level_) {
            triggered_ = true;
        }
        prev_sample_ = x;

        fine_ring_[fine_head_] = x;
        fine_flags_[fine_head_] = static_cast<uint8_t>((clip_here ? 1u : 0u) | (gap_here ? 2u : 0u));
        fine_head_ = (fine_head_ + 1) % kFineRingLen;
        if (fine_filled_ < kFineRingLen) {
            ++fine_filled_;
        }

        if (cur_cnt_ == 0) {
            cur_min_ = x;
            cur_max_ = x;
            local_sq = x * x;
            cur_clip_ = clip_here;
            cur_gap_ = gap_here;
        } else {
            if (x < cur_min_) cur_min_ = x;
            if (x > cur_max_) cur_max_ = x;
            local_sq += x * x;
            cur_clip_ = cur_clip_ || clip_here;
            cur_gap_ = cur_gap_ || gap_here;
        }
        ++cur_cnt_;

        if (cur_cnt_ >= kCoarseBucketSamps) {
            WaveformEnvelopePoint pt;
            pt.min_val = cur_min_;
            pt.max_val = cur_max_;
            pt.rms_val = std::sqrt(local_sq / static_cast<float>(cur_cnt_));
            pt.clipped = cur_clip_;
            pt.gap = cur_gap_;

            coarse_ring_[coarse_head_] = pt;
            coarse_head_ = (coarse_head_ + 1) % kCoarseRingLen;
            if (coarse_filled_ < kCoarseRingLen) {
                ++coarse_filled_;
            }
            cur_cnt_ = 0;
            local_sq = 0.0f;
        }
    }
    cur_sum_sq_ = static_cast<double>(local_sq);
}

WaveformSnapshot WaveformCapture::snapshot(uint16_t requested_points) const {
    if (frozen_) {
        return frozen_snapshot_;
    }

    WaveformSnapshot out{};
    out.tap = tap_;
    out.timebase_ms = timebase_ms_;
    out.frozen = false;
    out.triggered = triggered_;

    uint16_t npts = std::max<uint16_t>(16, std::min<uint16_t>(requested_points, kWaveformMaxPoints));
    out.point_count = 0;

    double total_sq = 0.0;
    size_t total_n = 0;
    float max_abs = 0.0f;

    if (timebase_ms_ <= 100.0) {
        size_t req_samples = static_cast<size_t>(std::llround(timebase_ms_ * 0.001 * fs_hz_));
        size_t avail = std::min(req_samples, fine_filled_);
        if (avail == 0) {
            return out;
        }
        uint16_t actual_pts = static_cast<uint16_t>(std::min<size_t>(npts, avail));
        size_t start_pos = (fine_head_ + kFineRingLen - avail) % kFineRingLen;

        for (uint16_t p = 0; p < actual_pts; ++p) {
            size_t b0 = (static_cast<size_t>(p) * avail) / actual_pts;
            size_t b1 = (static_cast<size_t>(p + 1) * avail) / actual_pts;
            if (b1 <= b0) b1 = b0 + 1;

            float mn = 1.0e30f;
            float mx = -1.0e30f;
            double sq = 0.0;
            bool clip = false;
            bool gap = false;
            for (size_t i = b0; i < b1; ++i) {
                size_t idx = (start_pos + i) % kFineRingLen;
                float v = fine_ring_[idx];
                uint8_t fl = fine_flags_[idx];
                if (v < mn) mn = v;
                if (v > mx) mx = v;
                sq += static_cast<double>(v) * static_cast<double>(v);
                if (fl & 1u) clip = true;
                if (fl & 2u) gap = true;
            }
            size_t cnt = b1 - b0;
            out.points[p].min_val = mn;
            out.points[p].max_val = mx;
            out.points[p].rms_val = static_cast<float>(std::sqrt(sq / static_cast<double>(cnt)));
            out.points[p].clipped = clip;
            out.points[p].gap = gap;

            total_sq += sq;
            total_n += cnt;
            max_abs = std::max(max_abs, std::max(std::fabs(mn), std::fabs(mx)));
            if (clip) out.any_clipped = true;
            if (gap) out.any_gap = true;
        }
        out.point_count = actual_pts;
        out.timebase_ms = 1000.0 * avail / fs_hz_;
    } else {
        size_t req_buckets = static_cast<size_t>(std::llround(timebase_ms_ / 5.0));
        size_t avail = std::min(req_buckets, coarse_filled_);
        if (avail == 0) {
            return out;
        }
        uint16_t actual_pts = static_cast<uint16_t>(std::min<size_t>(npts, avail));
        size_t start_pos = (coarse_head_ + kCoarseRingLen - avail) % kCoarseRingLen;

        for (uint16_t p = 0; p < actual_pts; ++p) {
            size_t b0 = (static_cast<size_t>(p) * avail) / actual_pts;
            size_t b1 = (static_cast<size_t>(p + 1) * avail) / actual_pts;
            if (b1 <= b0) b1 = b0 + 1;

            float mn = 1.0e30f;
            float mx = -1.0e30f;
            double sq = 0.0;
            bool clip = false;
            bool gap = false;
            for (size_t i = b0; i < b1; ++i) {
                size_t idx = (start_pos + i) % kCoarseRingLen;
                const WaveformEnvelopePoint& c = coarse_ring_[idx];
                if (c.min_val < mn) mn = c.min_val;
                if (c.max_val > mx) mx = c.max_val;
                sq += static_cast<double>(c.rms_val) * static_cast<double>(c.rms_val);
                if (c.clipped) clip = true;
                if (c.gap) gap = true;
            }
            size_t cnt = b1 - b0;
            out.points[p].min_val = mn;
            out.points[p].max_val = mx;
            out.points[p].rms_val = static_cast<float>(std::sqrt(sq / static_cast<double>(cnt)));
            out.points[p].clipped = clip;
            out.points[p].gap = gap;

            total_sq += sq;
            total_n += cnt;
            max_abs = std::max(max_abs, std::max(std::fabs(mn), std::fabs(mx)));
            if (clip) out.any_clipped = true;
            if (gap) out.any_gap = true;
        }
        out.point_count = actual_pts;
        out.timebase_ms = 1000.0 * avail * kCoarseBucketSamps / fs_hz_;
    }

    out.window_rms = (total_n > 0) ? static_cast<float>(std::sqrt(total_sq / static_cast<double>(total_n))) : 0.0f;
    out.window_peak = max_abs;
    return out;
}

} // namespace suara
