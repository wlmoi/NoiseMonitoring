#include "octave_analyzer.h"
#include <algorithm>
#include <cstring>

namespace suara {

namespace {
template <size_t Slots>
void advance_energy_ring(size_t slot, const double* energies, const uint32_t* counts,
                         double (&energy_ring)[Slots][kOctaveBandCount],
                         uint32_t (&count_ring)[Slots][kOctaveBandCount],
                         double* rolling_energy, uint32_t* rolling_counts) {
    for (size_t band = 0; band < kOctaveBandCount; ++band) {
        rolling_energy[band] += energies[band] - energy_ring[slot][band];
        rolling_counts[band] -= count_ring[slot][band];
        rolling_counts[band] += counts[band];
        energy_ring[slot][band] = energies[band];
        count_ring[slot][band] = counts[band];
    }

    // Rebase one band per slot to bound cancellation error without a full scan on any block.
    // Both production rings have more slots than bands.
    static_assert(Slots >= kOctaveBandCount);
    if (slot < kOctaveBandCount) {
        double energy = 0.0;
        for (size_t i = 0; i < Slots; ++i) energy += energy_ring[i][slot];
        rolling_energy[slot] = energy;
    }
}
} // namespace

OctaveAnalyzer::OctaveAnalyzer()
    : fs_hz_(static_cast<double>(kSampleRateHz)),
      ring_1s_head_(0),
      cur_1s_input_samples_(0),
      ring_60s_head_(0),
      has_valid_data_(false)
{
    init(fs_hz_);
}

void OctaveAnalyzer::init(double sample_rate_hz) {
    fs_hz_ = (sample_rate_hz > 0.0) ? sample_rate_hz : static_cast<double>(kSampleRateHz);
    for (size_t s = 0; s < coeffs::kDecimationStageCount; ++s) {
        decimators_[s].configure(coeffs::kDecimator2xSos, coeffs::kDecimatorSosCount);
    }
    for (size_t b = 0; b < kOctaveBandCount; ++b) {
        band_filters_[b].configure(coeffs::kOctaveBandSos[b], coeffs::kOctaveBandSosCount);
    }
    reset();
}

void OctaveAnalyzer::reset() {
    for (size_t s = 0; s < coeffs::kDecimationStageCount; ++s) {
        decimators_[s].reset();
        decim_phase_[s] = 0;
    }
    for (size_t b = 0; b < kOctaveBandCount; ++b) {
        band_filters_[b].reset();
    }
    std::memset(ring_1s_sum_sq_, 0, sizeof(ring_1s_sum_sq_));
    std::memset(ring_1s_counts_, 0, sizeof(ring_1s_counts_));
    std::memset(cur_1s_sum_sq_, 0, sizeof(cur_1s_sum_sq_));
    std::memset(cur_1s_counts_, 0, sizeof(cur_1s_counts_));
    std::memset(ring_60s_sum_sq_, 0, sizeof(ring_60s_sum_sq_));
    std::memset(ring_60s_counts_, 0, sizeof(ring_60s_counts_));
    std::memset(session_sum_sq_, 0, sizeof(session_sum_sq_));
    std::memset(session_counts_, 0, sizeof(session_counts_));
    ring_1s_head_ = 0;
    std::memset(rolling_1s_sum_sq_, 0, sizeof(rolling_1s_sum_sq_));
    std::memset(rolling_1s_counts_, 0, sizeof(rolling_1s_counts_));
    cur_1s_input_samples_ = 0;
    ring_60s_head_ = 0;
    std::memset(rolling_60s_sum_sq_, 0, sizeof(rolling_60s_sum_sq_));
    std::memset(rolling_60s_counts_, 0, sizeof(rolling_60s_counts_));
    has_valid_data_ = false;
    reset_max_hold();
}

void OctaveAnalyzer::reset_max_hold() {
    for (size_t b = 0; b < kOctaveBandCount; ++b) {
        max_hold_z_db_[b] = NAN;
    }
}

void OctaveAnalyzer::commit_1s_bucket() {
    advance_energy_ring(ring_60s_head_, cur_1s_sum_sq_, cur_1s_counts_,
                        ring_60s_sum_sq_, ring_60s_counts_, rolling_60s_sum_sq_, rolling_60s_counts_);
    for (size_t b = 0; b < kOctaveBandCount; ++b) {
        cur_1s_sum_sq_[b] = 0.0;
        cur_1s_counts_[b] = 0;
    }
    ring_60s_head_ = (ring_60s_head_ + 1) % kSec60Slots;
    cur_1s_input_samples_ = 0;
}

void OctaveAnalyzer::process_block(const double* p_z, size_t count, bool settling) {
    if (!p_z || count == 0) {
        return;
    }
    float tmp[kBlockSizeSamples];
    size_t offset = 0;
    while (offset < count) {
        size_t chunk = std::min(count - offset, kBlockSizeSamples);
        for (size_t i = 0; i < chunk; ++i) {
            tmp[i] = static_cast<float>(p_z[offset + i]);
        }
        process_block_f32(tmp, chunk, settling);
        offset += chunk;
    }
}

void OctaveAnalyzer::process_block_f32(const float* p_z, size_t count, bool settling) {
    if (!p_z || count == 0) {
        return;
    }

    // Process in chunks <= kBlockSizeSamples so fixed stage buffers never overflow
    size_t offset = 0;
    while (offset < count) {
        size_t chunk = std::min(count - offset, kBlockSizeSamples);

        // Stage 0 = full rate (48 kHz)
        std::memcpy(stage_buf_f32_[0], p_z + offset, chunk * sizeof(float));
        stage_len_[0] = chunk;

        // Shared 6-stage continuous 2x decimation tree using ESP-DSP dsps_biquad_f32
        for (size_t s = 0; s < coeffs::kDecimationStageCount; ++s) {
            size_t in_len = stage_len_[s];
            if (in_len == 0) {
                stage_len_[s + 1] = 0;
                continue;
            }
            decimators_[s].process_block_f32(stage_buf_f32_[s], decim_tmp_f32_, in_len);

            float* out_ptr = stage_buf_f32_[s + 1];
            size_t out_len = 0;
            uint8_t phase = decim_phase_[s];
            for (size_t i = 0; i < in_len; ++i) {
                if (phase == 0) {
                    out_ptr[out_len++] = decim_tmp_f32_[i];
                }
                phase ^= 1u;
            }
            decim_phase_[s] = phase;
            stage_len_[s + 1] = out_len;
        }

        // Run all 31 bandpass filters at their assigned decimation stage via dsps_biquad_f32
        // and accumulate block energy in hardware float -> double long-term Leq accumulators
        double block_sum_sq[kOctaveBandCount];
        uint32_t block_cnt[kOctaveBandCount];

        for (size_t b = 0; b < kOctaveBandCount; ++b) {
            uint8_t st = coeffs::kOctaveBandRegistry[b].decimation_stage;
            size_t len = stage_len_[st];
            if (len == 0) {
                block_sum_sq[b] = 0.0;
                block_cnt[b] = 0;
                continue;
            }
            band_filters_[b].process_block_f32(stage_buf_f32_[st], band_tmp_f32_, len);

            float e_sum = 0.0f;
            for (size_t i = 0; i < len; ++i) {
                float y = band_tmp_f32_[i];
                e_sum += y * y;
            }
            block_sum_sq[b] = static_cast<double>(e_sum);
            block_cnt[b] = static_cast<uint32_t>(len);
        }

        if (!settling) {
            advance_energy_ring(ring_1s_head_, block_sum_sq, block_cnt,
                                ring_1s_sum_sq_, ring_1s_counts_, rolling_1s_sum_sq_, rolling_1s_counts_);
            for (size_t b = 0; b < kOctaveBandCount; ++b) {
                cur_1s_sum_sq_[b] += block_sum_sq[b];
                cur_1s_counts_[b] += block_cnt[b];

                session_sum_sq_[b] += block_sum_sq[b];
                session_counts_[b] += block_cnt[b];
            }

            ring_1s_head_ = (ring_1s_head_ + 1) % kSub1sSlots;

            cur_1s_input_samples_ += static_cast<uint32_t>(chunk);
            if (cur_1s_input_samples_ >= static_cast<uint32_t>(fs_hz_)) {
                // Update max hold from the completed 1-second band levels
                for (size_t b = 0; b < kOctaveBandCount; ++b) {
                    if (cur_1s_counts_[b] > 0) {
                        double db = math::mean_square_pa_to_db_spl(
                            cur_1s_sum_sq_[b] / static_cast<double>(cur_1s_counts_[b])
                        );
                        if (std::isfinite(db)) {
                            if (!std::isfinite(max_hold_z_db_[b]) || db > max_hold_z_db_[b]) {
                                max_hold_z_db_[b] = db;
                            }
                        }
                    }
                }
                commit_1s_bucket();
            }

            has_valid_data_ = true;
        }

        offset += chunk;
    }
}

OctaveSpectrumSnapshot OctaveAnalyzer::snapshot(double broadband_lzeq_1s_db) const {
    OctaveSpectrumSnapshot out{};
    out.valid = has_valid_data_;
    out.dominant_band_index = 0;

    double max_band_db = -1.0e9;

    for (size_t b = 0; b < kOctaveBandCount; ++b) {
        if (!has_valid_data_) {
            out.leq_1s_z_db[b] = NAN;
            out.leq_60s_z_db[b] = NAN;
            out.leq_session_z_db[b] = NAN;
            out.max_hold_z_db[b] = NAN;
            out.leq_1s_a_db[b] = NAN;
            out.leq_1s_c_db[b] = NAN;
            continue;
        }

        // 1-second rolling Leq
        const double sum1 = std::max(0.0, rolling_1s_sum_sq_[b]);
        const uint32_t cnt1 = rolling_1s_counts_[b];
        double db1 = (cnt1 > 0) ? math::mean_square_pa_to_db_spl(sum1 / static_cast<double>(cnt1)) : NAN;
        out.leq_1s_z_db[b] = db1;

        // 60-second rolling Leq (includes active partial second + completed 1s buckets)
        const double sum60 = cur_1s_sum_sq_[b] + std::max(0.0, rolling_60s_sum_sq_[b]);
        const uint32_t cnt60 = cur_1s_counts_[b] + rolling_60s_counts_[b];
        out.leq_60s_z_db[b] = (cnt60 > 0)
                                  ? math::mean_square_pa_to_db_spl(sum60 / static_cast<double>(cnt60))
                                  : NAN;

        // Session Leq
        out.leq_session_z_db[b] = (session_counts_[b] > 0)
                                      ? math::mean_square_pa_to_db_spl(
                                            session_sum_sq_[b] / static_cast<double>(session_counts_[b])
                                        )
                                      : NAN;

        // Max hold (use live 1s if first full second hasn't committed yet)
        if (std::isfinite(max_hold_z_db_[b])) {
            out.max_hold_z_db[b] = std::isfinite(db1) ? std::max(max_hold_z_db_[b], db1) : max_hold_z_db_[b];
        } else {
            out.max_hold_z_db[b] = db1;
        }

        // Weighted per-band levels for display & diagnostic cross-check ONLY
        out.leq_1s_a_db[b] = std::isfinite(db1) ? (db1 + coeffs::kOctaveAWeightingOffsetDb[b]) : NAN;
        out.leq_1s_c_db[b] = std::isfinite(db1) ? (db1 + coeffs::kOctaveCWeightingOffsetDb[b]) : NAN;

        if (std::isfinite(db1) && db1 > max_band_db) {
            max_band_db = db1;
            out.dominant_band_index = static_cast<uint8_t>(b);
        }
    }

    // Diagnostic band-summed totals ONLY (NEVER used as primary broadband LZeq/LAeq/LCeq!)
    out.band_sum_z_diagnostic_db = math::energy_sum_db(out.leq_1s_z_db, kOctaveBandCount);
    out.band_sum_a_diagnostic_db = math::energy_sum_db(out.leq_1s_a_db, kOctaveBandCount);
    out.band_sum_c_diagnostic_db = math::energy_sum_db(out.leq_1s_c_db, kOctaveBandCount);

    if (std::isfinite(broadband_lzeq_1s_db) && std::isfinite(out.band_sum_z_diagnostic_db)) {
        out.broadband_vs_bandsum_diff_z_db = broadband_lzeq_1s_db - out.band_sum_z_diagnostic_db;
    } else {
        out.broadband_vs_bandsum_diff_z_db = NAN;
    }

    return out;
}

double OctaveAnalyzer::band_analytical_response_db(size_t band_idx, double f_hz) const {
    if (band_idx >= kOctaveBandCount || f_hz <= 0.0) {
        return NAN;
    }
    const OctaveBandInfo& info = coeffs::kOctaveBandRegistry[band_idx];
    double resp = band_filters_[band_idx].magnitude_db(f_hz, info.stage_fs_hz);
    for (uint8_t s = 0; s < info.decimation_stage; ++s) {
        double stage_in_fs = fs_hz_ / static_cast<double>(1u << s);
        resp += decimators_[s].magnitude_db(f_hz, stage_in_fs);
    }
    return resp;
}

} // namespace suara
