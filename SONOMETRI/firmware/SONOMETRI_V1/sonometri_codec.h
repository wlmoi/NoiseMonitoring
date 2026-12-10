#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sonometri_types.h"

// ============================================================================
// SONOMETRI V1 — Explicit Little-Endian Binary Codec (SNM1 v1) & IEEE CRC32
// ============================================================================
// Guarantees zero dependency on struct packing, compiler padding, or sizeof().
// Runs bit-identically on ESP32-S3 (Xtensa) and Host C++17 unit tests (x86_64).
// ============================================================================

namespace sonometri_codec {

inline uint32_t crc32Ieee(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = 0u - (crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

inline uint32_t hashNodeId(const char* node_id) {
    if (!node_id) return 0u;
    return crc32Ieee(reinterpret_cast<const uint8_t*>(node_id), strlen(node_id));
}

// --- Explicit Little-Endian Primitives ---
inline void writeU16Le(uint8_t* dst, uint16_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

inline void writeI16Le(uint8_t* dst, int16_t v) {
    writeU16Le(dst, static_cast<uint16_t>(v));
}

inline void writeU24Le(uint8_t* dst, uint32_t v) {
    const uint32_t clamped = (v > 0xFFFFFFu) ? 0xFFFFFFu : v;
    dst[0] = static_cast<uint8_t>(clamped & 0xFFu);
    dst[1] = static_cast<uint8_t>((clamped >> 8) & 0xFFu);
    dst[2] = static_cast<uint8_t>((clamped >> 16) & 0xFFu);
}

inline void writeU32Le(uint8_t* dst, uint32_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

inline void writeU64Le(uint8_t* dst, uint64_t v) {
    writeU32Le(dst, static_cast<uint32_t>(v & 0xFFFFFFFFULL));
    writeU32Le(dst + 4, static_cast<uint32_t>((v >> 32) & 0xFFFFFFFFULL));
}

inline uint16_t readU16Le(const uint8_t* src) {
    return static_cast<uint16_t>(src[0]) |
           (static_cast<uint16_t>(src[1]) << 8);
}

inline int16_t readI16Le(const uint8_t* src) {
    return static_cast<int16_t>(readU16Le(src));
}

inline uint32_t readU24Le(const uint8_t* src) {
    return static_cast<uint32_t>(src[0]) |
           (static_cast<uint32_t>(src[1]) << 8) |
           (static_cast<uint32_t>(src[2]) << 16);
}

inline uint32_t readU32Le(const uint8_t* src) {
    return static_cast<uint32_t>(src[0]) |
           (static_cast<uint32_t>(src[1]) << 8) |
           (static_cast<uint32_t>(src[2]) << 16) |
           (static_cast<uint32_t>(src[3]) << 24);
}

inline uint64_t readU64Le(const uint8_t* src) {
    return static_cast<uint64_t>(readU32Le(src)) |
           (static_cast<uint64_t>(readU32Le(src + 4)) << 32);
}

// Convert floating-point dB to explicit int16 centi-dB with sentinel guard
inline int16_t dbToCentiDb(double db, bool valid) {
    if (!valid || !isfinite(db)) return sonometri::kSentinelInvalidCentiDb;
    if (db < -20.0)  db = -20.0;
    if (db > 150.0)  db = 150.0;
    const double scaled = db * 100.0;
    const long rounded = (scaled >= 0.0) ? static_cast<long>(scaled + 0.5)
                                         : static_cast<long>(scaled - 0.5);
    return static_cast<int16_t>(rounded);
}

inline uint16_t hzToU16(float hz, bool dom_valid) {
    if (!dom_valid || !isfinite(hz) || hz < 20.0f || hz > 20000.0f) {
        return sonometri::kSentinelUnknownDomHz;
    }
    return static_cast<uint16_t>(hz + 0.5f);
}

// Serialize single 14-byte regular record payload (explicit byte offsets per DATA_FORMAT.md §2.2)
inline void encodeRecord14(const sonometri::RegularRecord10s& rec, uint8_t out14[sonometri::kRecordPayloadBytes]) {
    writeU32Le(out14 + 0, rec.interval_start_s);
    writeI16Le(out14 + 4, rec.laeq_10s_cdb);
    writeI16Le(out14 + 6, rec.lzeq_10s_cdb);
    writeU16Le(out14 + 8, rec.dom_hz);
    writeU24Le(out14 + 10, rec.sample_count);
    out14[13] = rec.flags;
}

inline void decodeRecord14(const uint8_t in14[sonometri::kRecordPayloadBytes],
                           uint64_t record_id,
                           sonometri::RegularRecord10s& out_rec) {
    out_rec.record_id        = record_id;
    out_rec.interval_start_s = readU32Le(in14 + 0);
    out_rec.laeq_10s_cdb     = readI16Le(in14 + 4);
    out_rec.lzeq_10s_cdb     = readI16Le(in14 + 6);
    out_rec.dom_hz           = readU16Le(in14 + 8);
    out_rec.sample_count     = readU24Le(in14 + 10);
    out_rec.flags            = in14[13];
}

// FLOW[STO-002]: Serialisasi eksplisit payload 14 B dan header SNM1
// Encodes a complete SNM1 chunk (40 B header + N*14 B payload + 4 B CRC32).
// Returns total encoded byte length, or 0 on invalid arguments/buffer too small.
inline size_t encodeChunk(const sonometri::ChunkHeader& hdr,
                          const sonometri::RegularRecord10s* recs,
                          uint8_t* out_buf,
                          size_t out_cap) {
    if (!recs || !out_buf || hdr.record_count == 0u || hdr.record_count > sonometri::kRecordsPerChunk) {
        return 0u;
    }
    const size_t body_len = sonometri::kChunkHeaderBytes +
                            static_cast<size_t>(hdr.record_count) * sonometri::kRecordPayloadBytes;
    const size_t total_len = body_len + sonometri::kChunkCrcBytes;
    if (out_cap < total_len) return 0u;

    // 40-byte Header (DATA_FORMAT.md §2.1)
    out_buf[0] = 'S'; out_buf[1] = 'N'; out_buf[2] = 'M'; out_buf[3] = '1';
    out_buf[4] = hdr.format_version;
    out_buf[5] = hdr.record_count;
    out_buf[6] = hdr.mic_profile_id;
    out_buf[7] = hdr.cal_profile_id;
    writeU32Le(out_buf + 8,  hdr.node_id_hash);
    writeU32Le(out_buf + 12, hdr.boot_session_id);
    writeU64Le(out_buf + 16, hdr.first_record_id);
    writeU32Le(out_buf + 24, hdr.base_utc_s);
    writeU32Le(out_buf + 28, hdr.base_mono_s);
    writeI16Le(out_buf + 32, hdr.cal_offset_cdb);
    writeI16Le(out_buf + 34, hdr.mic_sens_cdb);
    out_buf[36] = hdr.chunk_flags;
    out_buf[37] = 0u; out_buf[38] = 0u; out_buf[39] = 0u;

    for (uint8_t i = 0u; i < hdr.record_count; ++i) {
        encodeRecord14(recs[i], out_buf + sonometri::kChunkHeaderBytes +
                                static_cast<size_t>(i) * sonometri::kRecordPayloadBytes);
    }

    const uint32_t crc = crc32Ieee(out_buf, body_len);
    writeU32Le(out_buf + body_len, crc);
    return total_len;
}

// Decodes and verifies CRC32 of an SNM1 chunk buffer.
inline bool decodeChunk(const uint8_t* in_buf,
                        size_t in_len,
                        sonometri::ChunkHeader& out_hdr,
                        sonometri::RegularRecord10s* out_recs,
                        size_t max_recs) {
    if (!in_buf || !out_recs || in_len < sonometri::kChunkHeaderBytes + sonometri::kRecordPayloadBytes + sonometri::kChunkCrcBytes) {
        return false;
    }
    if (in_buf[0] != 'S' || in_buf[1] != 'N' || in_buf[2] != 'M' || in_buf[3] != '1') {
        return false;
    }
    const uint8_t ver = in_buf[4];
    const uint8_t cnt = in_buf[5];
    if (ver != sonometri::kFormatVersion || cnt == 0u || cnt > sonometri::kRecordsPerChunk || cnt > max_recs) {
        return false;
    }
    const size_t body_len = sonometri::kChunkHeaderBytes +
                            static_cast<size_t>(cnt) * sonometri::kRecordPayloadBytes;
    const size_t expected_len = body_len + sonometri::kChunkCrcBytes;
    if (in_len < expected_len) return false;

    const uint32_t stored_crc = readU32Le(in_buf + body_len);
    const uint32_t calc_crc   = crc32Ieee(in_buf, body_len);
    if (stored_crc != calc_crc) return false;

    out_hdr.format_version  = ver;
    out_hdr.record_count    = cnt;
    out_hdr.mic_profile_id  = in_buf[6];
    out_hdr.cal_profile_id  = in_buf[7];
    out_hdr.node_id_hash    = readU32Le(in_buf + 8);
    out_hdr.boot_session_id = readU32Le(in_buf + 12);
    out_hdr.first_record_id = readU64Le(in_buf + 16);
    out_hdr.base_utc_s      = readU32Le(in_buf + 24);
    out_hdr.base_mono_s     = readU32Le(in_buf + 28);
    out_hdr.cal_offset_cdb  = readI16Le(in_buf + 32);
    out_hdr.mic_sens_cdb    = readI16Le(in_buf + 34);
    out_hdr.chunk_flags     = in_buf[36];

    for (uint8_t i = 0u; i < cnt; ++i) {
        decodeRecord14(in_buf + sonometri::kChunkHeaderBytes +
                       static_cast<size_t>(i) * sonometri::kRecordPayloadBytes,
                       out_hdr.first_record_id + static_cast<uint64_t>(i),
                       out_recs[i]);
    }
    return true;
}

} // namespace sonometri_codec
