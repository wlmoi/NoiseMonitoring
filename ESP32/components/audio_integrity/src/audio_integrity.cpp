#include "audio_integrity.h"

#include <algorithm>
#include <cstdlib>

namespace suara {
namespace audio {

AudioIntegrityMonitor::AudioIntegrityMonitor(uint32_t nominal_sample_rate_hz)
    : nominal_fs_(nominal_sample_rate_hz > 0 ? nominal_sample_rate_hz : kDefaultSampleRateHz) {
    reset();
}

void AudioIntegrityMonitor::reset() {
    counters_ = AudioIntegrityCounters{};
    counters_.estimated_sample_rate_hz = static_cast<double>(nominal_fs_);
    has_started_ = false;
}

void AudioIntegrityMonitor::observeAcquiredBlock(AudioBlock& block, bool dma_overrun) {
    if (dma_overrun) {
        counters_.dma_overruns++;
        block.discontinuity = true;
    }

    const uint16_t n = block.count <= kBlockSamples ? block.count : static_cast<uint16_t>(kBlockSamples);
    block.count = n;

    if (!has_started_) {
        has_started_ = true;
        counters_.first_timestamp_us = block.timestamp_us;
        counters_.last_timestamp_us = block.timestamp_us;
        counters_.last_seq = block.seq;
        counters_.samples_expected = n;
    } else {
        // Detect sequence gaps
        if (block.seq > counters_.last_seq + 1) {
            uint64_t missing_blocks = block.seq - counters_.last_seq - 1;
            uint64_t lost = missing_blocks * kBlockSamples;
            counters_.samples_lost += lost;
            counters_.samples_expected += lost;
            block.discontinuity = true;
        }
        // Detect monotonic timestamp gap (> 1.5x expected block period)
        const double expected_block_us = (1e6 * static_cast<double>(n)) / static_cast<double>(nominal_fs_);
        const int64_t dt_us = block.timestamp_us - counters_.last_timestamp_us;
        if (dt_us > static_cast<int64_t>(expected_block_us * 1.75) && !block.discontinuity) {
            double missed_f = (static_cast<double>(dt_us) - expected_block_us) *
                              static_cast<double>(nominal_fs_) / 1e6;
            if (missed_f > 0.5) {
                uint64_t missed = static_cast<uint64_t>(std::llround(missed_f));
                counters_.samples_lost += missed;
                counters_.samples_expected += missed;
                block.discontinuity = true;
            }
        }
        counters_.samples_expected += n;
        counters_.last_seq = block.seq;
        counters_.last_timestamp_us = block.timestamp_us;
    }

    // Analyze sample health (all-zero, stuck constant, clipping, lag-1 autocorrelation)
    bool all_zero = (n > 0);
    bool all_equal = (n > 1);
    int32_t first_val = (n > 0) ? block.samples[0] : 0;
    int32_t peak_abs = 0;
    uint16_t clipped = 0;

    double mean = 0.0;
    for (uint16_t i = 0; i < n; ++i) {
        const int32_t s = block.samples[i];
        if (s != 0) all_zero = false;
        if (s != first_val) all_equal = false;
        const int32_t a = (s == kPcm24MinNegative) ? kPcm24MaxPositive : std::abs(s);
        if (a > peak_abs) peak_abs = a;
        if (a >= kPcm24ClipThreshold) clipped++;
        mean += static_cast<double>(s);
    }
    if (n > 0) mean /= static_cast<double>(n);

    double num = 0.0;
    double den = 0.0;
    for (uint16_t i = 0; i < n; ++i) {
        const double x = static_cast<double>(block.samples[i]) - mean;
        den += x * x;
        if (i + 1 < n) {
            const double xn = static_cast<double>(block.samples[i + 1]) - mean;
            num += x * xn;
        }
    }
    const double lag1 = (den > 1e-9) ? (num / den) : 0.0;

    block.all_zero = all_zero;
    block.clipped_count = clipped;
    block.valid = (n > 0) && !all_zero && !all_equal;

    counters_.blocks_received++;
    counters_.samples_acquired += n;
    counters_.samples_clipped += clipped;
    counters_.last_peak_abs = peak_abs;
    counters_.last_lag1_corr = lag1;

    if (all_zero) {
        counters_.zero_blocks++;
        counters_.samples_invalid += n;
    } else if (all_equal) {
        counters_.stuck_blocks++;
        counters_.samples_invalid += n;
    }

    counters_.mic_signal_healthy = block.valid && (clipped == 0);

    // Estimate effective sample rate and clock drift after >= 1 second of acquisition
    const int64_t elapsed_us = counters_.last_timestamp_us - counters_.first_timestamp_us;
    if (elapsed_us >= 1000000 && counters_.samples_acquired > n) {
        const double elapsed_s = static_cast<double>(elapsed_us) * 1e-6;
        const double acquired_since_first = static_cast<double>(counters_.samples_acquired - n);
        counters_.estimated_sample_rate_hz = acquired_since_first / elapsed_s;
        counters_.clock_drift_ppm =
            ((counters_.estimated_sample_rate_hz - static_cast<double>(nominal_fs_)) /
             static_cast<double>(nominal_fs_)) * 1e6;
        // Flag warning if drift exceeds 1000 ppm (0.1%) when no sample loss occurred
        counters_.clock_drift_warning =
            (counters_.samples_lost == 0) && (std::fabs(counters_.clock_drift_ppm) > 1000.0);
    }
}

void AudioIntegrityMonitor::markProcessed(uint32_t count) {
    counters_.samples_processed += count;
}

void AudioIntegrityMonitor::markRecorded(uint32_t count) {
    counters_.samples_recorded += count;
}

void AudioIntegrityMonitor::reportExplicitLoss(uint32_t lost_samples, bool dma_overrun) {
    counters_.samples_lost += lost_samples;
    counters_.samples_expected += lost_samples;
    if (dma_overrun) {
        counters_.dma_overruns++;
    }
}

} // namespace audio
} // namespace suara
