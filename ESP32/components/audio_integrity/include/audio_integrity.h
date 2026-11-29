#pragma once

#include <cstddef>
#include <cstdint>
#include <cmath>

namespace suara {
namespace audio {

static constexpr uint32_t kDefaultSampleRateHz = 48000u;
static constexpr size_t   kBlockSamples        = 512u;   // 10.6667 ms at 48 kHz
static constexpr int32_t  kPcm24MaxPositive    = 8388607;  //  2^23 - 1
static constexpr int32_t  kPcm24MinNegative    = -8388608; // -2^23
static constexpr int32_t  kPcm24ClipThreshold  = 8380000;  // ~ -0.01 dBFS
static constexpr double   kBlockDeadlineMs     = (1000.0 * kBlockSamples) / kDefaultSampleRateHz;

// Portable, UB-free 24-bit signed PCM extraction from 32-bit MSB-aligned I2S slot
inline int32_t extractPcm24FromSlot32(uint32_t raw_slot) {
    uint32_t u24 = (raw_slot >> 8) & 0x00FFFFFFu;
    if (u24 & 0x00800000u) {
        u24 |= 0xFF000000u;
    }
    return static_cast<int32_t>(u24);
}

// Pack 24-bit signed sample into 32-bit MSB-aligned I2S slot (for testing/injection)
inline uint32_t packPcm24ToSlot32(int32_t pcm24) {
    return (static_cast<uint32_t>(pcm24) & 0x00FFFFFFu) << 8;
}

enum class AudioSourceMode : uint8_t {
    I2S_HARDWARE = 0,
    DIGITAL_SELF_TEST = 1,
    HOST_SIMULATED = 2,
};

struct AudioBlock {
    uint64_t seq = 0;
    int64_t  timestamp_us = 0;
    uint32_t sample_rate_hz = kDefaultSampleRateHz;
    uint16_t count = 0;
    uint16_t clipped_count = 0;
    bool     valid = false;
    bool     discontinuity = false;
    bool     all_zero = false;
    bool     self_test = false;
    int32_t  samples[kBlockSamples] = {};
};

struct AudioIntegrityCounters {
    uint64_t blocks_received = 0;
    uint64_t samples_expected = 0;
    uint64_t samples_acquired = 0;
    uint64_t samples_processed = 0;
    uint64_t samples_lost = 0;
    uint64_t samples_invalid = 0;
    uint64_t samples_clipped = 0;
    uint64_t samples_recorded = 0;
    uint64_t dma_overruns = 0;
    uint64_t zero_blocks = 0;
    uint64_t stuck_blocks = 0;
    uint64_t last_seq = 0;

    int64_t  first_timestamp_us = 0;
    int64_t  last_timestamp_us = 0;
    double   estimated_sample_rate_hz = static_cast<double>(kDefaultSampleRateHz);
    double   clock_drift_ppm = 0.0;
    double   last_lag1_corr = 0.0;
    int32_t  last_peak_abs = 0;
    bool     mic_signal_healthy = false;
    bool     clock_drift_warning = false;

    double coveragePct() const {
        if (samples_expected == 0) return 0.0;
        double pct = 100.0 * static_cast<double>(samples_acquired) /
                     static_cast<double>(samples_expected);
        if (pct > 100.0) pct = 100.0;
        if (pct < 0.0) pct = 0.0;
        return pct;
    }

    double lossPct() const {
        if (samples_expected == 0) return 0.0;
        return 100.0 * static_cast<double>(samples_lost) /
               static_cast<double>(samples_expected);
    }
};

class AudioIntegrityMonitor {
public:
    explicit AudioIntegrityMonitor(uint32_t nominal_sample_rate_hz = kDefaultSampleRateHz);

    void reset();

    // Inspect an incoming acquired block, populate flags, update expected/lost/clipped/drift counters
    void observeAcquiredBlock(AudioBlock& block, bool dma_overrun = false);

    // Record downstream consumption
    void markProcessed(uint32_t count);
    void markRecorded(uint32_t count);
    void reportExplicitLoss(uint32_t lost_samples, bool dma_overrun = false);

    const AudioIntegrityCounters& counters() const { return counters_; }
    uint32_t nominalSampleRateHz() const { return nominal_fs_; }

private:
    uint32_t nominal_fs_;
    AudioIntegrityCounters counters_{};
    bool has_started_ = false;
};

} // namespace audio
} // namespace suara
