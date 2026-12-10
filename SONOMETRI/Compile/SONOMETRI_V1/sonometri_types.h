#pragma once

#include <stdint.h>
#include <stddef.h>

// ============================================================================
// SONOMETRI V1 — Explicit Data Contracts, Constants, Sentinels & Status Flags
// ============================================================================
// Matches SONOMETRI/DATA_FORMAT.md (SNM1 v1) 1:1.
// ============================================================================

namespace sonometri {

static constexpr uint32_t kSampleRateHz          = 48000u;
static constexpr uint32_t kSamplesPerBlock125ms  = 6000u;   // 48000 / 8 = 125 ms
static constexpr uint32_t kBlocksPerInterval10s  = 80u;     // 80 * 125 ms = 10.000 s
static constexpr uint32_t kSamplesPerInterval10s = kSamplesPerBlock125ms * kBlocksPerInterval10s; // 480000
static constexpr uint32_t kWarmupBlocksAfterBoot = 16u;     // 2.0 s DC/HPF settling

static constexpr uint32_t kTargetRetentionDays   = 62u;
static constexpr uint32_t kRecordsPerDay         = 8640u;   // 86400 / 10
static constexpr uint32_t kTargetRecords62Days   = kTargetRetentionDays * kRecordsPerDay; // 535680

// Binary format SNM1 v1 exact wire sizes (explicit serialization — never rely on sizeof!)
static constexpr uint8_t  kFormatVersion         = 1u;
static constexpr size_t   kChunkHeaderBytes      = 40u;
static constexpr size_t   kRecordPayloadBytes    = 14u;
static constexpr size_t   kChunkCrcBytes         = 4u;
static constexpr uint8_t  kRecordsPerChunk       = 60u;     // 60 * 10 s = 10 min/chunk
static constexpr size_t   kFullChunkBytes        = kChunkHeaderBytes + (kRecordsPerChunk * kRecordPayloadBytes) + kChunkCrcBytes; // 884 B
static constexpr uint32_t kMaxRingChunks62Days   = kTargetRecords62Days / kRecordsPerChunk; // 8928 chunks

// Explicit Sentinels (DATA_FORMAT.md §2.2)
static constexpr int16_t  kSentinelInvalidCentiDb = static_cast<int16_t>(-32768); // 0x8000
static constexpr uint16_t kSentinelUnknownDomHz   = 0xFFFFu;                      // Never use 0 Hz!
static constexpr uint64_t kMinValidUtcEpochS      = 1700000000ULL;

// Regular record flags bitmask (uint8_t)
static constexpr uint8_t kFlagValid       = 0x01u;
static constexpr uint8_t kFlagPartial     = 0x02u;
static constexpr uint8_t kFlagWarmup      = 0x04u;
static constexpr uint8_t kFlagClipping    = 0x08u;
static constexpr uint8_t kFlagGapOverrun  = 0x10u;
static constexpr uint8_t kFlagUtcValid    = 0x20u;
static constexpr uint8_t kFlagDomValid    = 0x40u;
static constexpr uint8_t kFlagSdSynced    = 0x80u;

// Chunk flags bitmask (uint8_t)
static constexpr uint8_t kChunkFlagUtcAnchored  = 0x01u;
static constexpr uint8_t kChunkFlagCameraActive = 0x02u;
static constexpr uint8_t kChunkFlagWifiActive   = 0x04u;
static constexpr uint8_t kChunkFlagSdActive     = 0x08u;
static constexpr uint8_t kChunkFlagPartialFlush = 0x10u;

enum class MicProfile : uint8_t {
    kMic0m  = 0u, // Internal INMP441, no external cable
    kMic1m  = 1u, // External head, 1 m differential link
    kMic10m = 2u  // External head, 10 m differential link (BELUM DIUJI)
};

enum class CalProfile : uint8_t {
    kNominalInmp441 = 0u, // -26.0 dBFS @ 94 dB SPL, offset 0.00 dB
    kUser1kHz94dB   = 1u, // User calibrated with 94 dB calibrator
    kUserOffset     = 2u, // Manual offset_db in NVS
    kLabSlmRef      = 3u  // Matched against calibrated reference SLM
};

enum class StorageHealth : uint8_t {
    kHealthy  = 0u, // LittleFS OK (+ SD synced if enabled)
    kPending  = 1u, // LittleFS OK, SD copy/backfill pending
    kFailed   = 2u, // LittleFS or SD write/mount failure
    kOverflow = 3u  // RAM writer queue overflow occurred
};

struct ChunkHeader {
    uint8_t  format_version   = kFormatVersion;
    uint8_t  record_count     = 0u;
    uint8_t  mic_profile_id   = static_cast<uint8_t>(MicProfile::kMic0m);
    uint8_t  cal_profile_id   = static_cast<uint8_t>(CalProfile::kNominalInmp441);
    uint32_t node_id_hash     = 0u;
    uint32_t boot_session_id  = 1u;
    uint64_t first_record_id  = 1u;
    uint32_t base_utc_s       = 0u;
    uint32_t base_mono_s      = 0u;
    int16_t  cal_offset_cdb   = 0;
    int16_t  mic_sens_cdb     = -2600; // -26.00 dBFS
    uint8_t  chunk_flags      = 0u;
};

struct RegularRecord10s {
    uint64_t record_id        = 0u;    // Reconstructed from header.first_record_id + idx
    uint32_t interval_start_s = 0u;    // UTC epoch s if kFlagUtcValid else monotonic uptime s
    int16_t  laeq_10s_cdb     = kSentinelInvalidCentiDb;
    int16_t  lzeq_10s_cdb     = kSentinelInvalidCentiDb;
    uint16_t dom_hz           = kSentinelUnknownDomHz;
    uint32_t sample_count     = 0u;    // Serialized as uint24 (0..16,777,215)
    uint8_t  flags            = 0u;
};

// Bounded RAM diagnostic trace entry (125 ms block, NOT 62-day history, NO raw PCM, NO octave array)
struct TraceBlock125ms {
    uint32_t boot_session_id  = 0u;
    uint32_t block_index      = 0u;
    uint32_t mono_start_ms    = 0u;
    uint32_t sample_count     = 0u;
    float    energy_a_pa2_sum = 0.0f;
    float    energy_z_pa2_sum = 0.0f;
    float    laeq_125ms_dba   = -120.0f;
    float    lzeq_125ms_dbz   = -120.0f;
    float    laf_125ms_dba    = -120.0f;
    uint16_t dom_block_hz     = kSentinelUnknownDomHz;
    uint8_t  flags            = 0u; // Uses kFlagValid/Warmup/Clipping/GapOverrun/DomValid
};

inline const char* micProfileName(uint8_t id) {
    switch (static_cast<MicProfile>(id)) {
        case MicProfile::kMic0m:  return "MIC-0M";
        case MicProfile::kMic1m:  return "MIC-1M";
        case MicProfile::kMic10m: return "MIC-10M";
        default:                  return "MIC-UNKNOWN";
    }
}

inline const char* calProfileName(uint8_t id) {
    switch (static_cast<CalProfile>(id)) {
        case CalProfile::kNominalInmp441: return "NOMINAL_INMP441";
        case CalProfile::kUser1kHz94dB:   return "USER_1KHZ_94DB";
        case CalProfile::kUserOffset:     return "USER_OFFSET";
        case CalProfile::kLabSlmRef:      return "LAB_SLM_REF";
        default:                          return "CAL_UNKNOWN";
    }
}

inline const char* storageHealthName(StorageHealth h) {
    switch (h) {
        case StorageHealth::kHealthy:  return "SEHAT";
        case StorageHealth::kPending:  return "TERTUNDA";
        case StorageHealth::kFailed:   return "GAGAL";
        case StorageHealth::kOverflow: return "OVERFLOW";
        default:                       return "UNKNOWN";
    }
}

inline const char* qualityStatusName(uint8_t flags, uint32_t sample_count) {
    if ((flags & kFlagValid) == 0u || sample_count == 0u) return "INVALID";
    if ((flags & kFlagPartial) != 0u || (flags & kFlagWarmup) != 0u ||
        (flags & kFlagGapOverrun) != 0u || sample_count != kSamplesPerInterval10s) {
        return "PARTIAL";
    }
    return "VALID";
}

} // namespace sonometri
