#pragma once

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#if SONOMETRI_ENABLE_SDMMC
#include <SD_MMC.h>
#endif

#include "sonometri_pins.h"
#include "sonometri_types.h"
#include "sonometri_codec.h"

// ============================================================================
// SONOMETRI V1 — 62-Day LittleFS Ring + Optional Async Deduplicated SD Mirror
// ============================================================================
// Rules enforced by design:
//   1. NEVER auto-format LittleFS or microSD on mount failure (formatOnFail=false).
//   2. Fixed 884 B chunk slots (40 B header + 60 * 14 B records + 4 B CRC32)
//      for 8,928 slots (535,680 records = 62 days @ 10 s) = 7,892,352 B (7.527 MiB).
//   3. Read-back CRC32 verification before reporting persisted or advancing NVS.
//   4. Monotonic record_id & boot_session_id stored in NVS (survives restarts/clock jumps).
//   5. Optional microSD mirror copies deduplicated chunks asynchronously; SD absent,
//      full, or failed NEVER blocks audio or deletes LittleFS records.
// ============================================================================

namespace sonometri_storage {

static constexpr const char* kLfsPartitionLabel = "ffat";
static constexpr const char* kLfsRingPath       = "/snm1_ring.bin";
static constexpr const char* kSdMirrorDir       = "/sonometri";
static constexpr const char* kSdMirrorPath      = "/sonometri/snm1_mirror.bin";
static constexpr const char* kNvsNamespace      = "sonometri_v1";

struct StorageStats {
    bool     lfs_mounted        = false;
    bool     sd_enabled_build   = (SONOMETRI_ENABLE_SDMMC != 0);
    bool     sd_mounted         = false;
    bool     sd_full            = false;
    bool     sd_write_error     = false;
    bool     queue_overflowed   = false;
    uint32_t boot_session_id    = 1u;
    uint64_t next_record_id     = 1u;
    uint32_t next_ring_slot     = 0u;
    uint32_t total_chunks_saved = 0u;
    uint32_t buffered_in_ram    = 0u;
    uint64_t sd_synced_rec_id   = 0u;
    uint32_t sd_synced_chunks   = 0u;
    uint32_t sd_pending_chunks  = 0u;
    uint32_t sd_retry_count     = 0u;
    uint64_t cloud_synced_rec_id = 0u;
    uint32_t verify_failures    = 0u;
    uint32_t lfs_total_bytes    = 0u;
    uint32_t lfs_used_bytes     = 0u;
    uint64_t sd_total_bytes     = 0u;
    uint64_t sd_used_bytes      = 0u;
    sonometri::StorageHealth health = sonometri::StorageHealth::kHealthy;
};

struct FlashRecordView {
    uint32_t boot_session_id  = 0u;
    uint64_t record_id        = 0u;
    uint32_t interval_start_s = 0u;
    uint32_t sample_count     = 0u;
    float    laeq_db          = -120.0f;
    float    lzeq_db          = -120.0f;
    uint16_t dom_hz           = sonometri::kSentinelUnknownDomHz;
    uint8_t  flags            = 0u;
    bool     from_flash       = false;
};

struct PersistedConfig {
    uint32_t boot_session_id = 1u;
    uint64_t next_record_id  = 1u;
    uint32_t next_ring_slot  = 0u;
    uint32_t total_chunks    = 0u;
    uint64_t sd_synced_id    = 0u;
    uint32_t sd_synced_slot  = 0u;
    uint32_t sd_synced_cnt   = 0u;
    uint64_t cloud_synced_id = 0u;
    uint8_t  mic_profile_id  = static_cast<uint8_t>(sonometri::MicProfile::kMic0m);
    uint8_t  cal_profile_id  = static_cast<uint8_t>(sonometri::CalProfile::kNominalInmp441);
    int16_t  cal_offset_cdb  = 0;
    int16_t  mic_sens_cdb    = -2600;
};

class StorageManager62d {
public:
    bool loadConfigFromNvs(const char* node_id) {
        if (node_id && node_id[0] != '\0') {
            strncpy(node_id_, node_id, sizeof(node_id_) - 1u);
            node_id_[sizeof(node_id_) - 1u] = '\0';
        }
        node_id_hash_ = sonometri_codec::hashNodeId(node_id_);

        if (!prefs_.begin(kNvsNamespace, false)) {
            return false;
        }
        cfg_.boot_session_id = prefs_.getUInt("boot_id", 0u) + 1u;
        cfg_.next_record_id  = prefs_.getULong64("next_rec", 1ULL);
        cfg_.next_ring_slot  = prefs_.getUInt("next_slot", 0u) % sonometri::kMaxRingChunks62Days;
        cfg_.total_chunks    = prefs_.getUInt("tot_chk", 0u);
        cfg_.sd_synced_id    = prefs_.getULong64("sd_sync_id", 0ULL);
        cfg_.sd_synced_slot  = prefs_.getUInt("sd_slot", 0u) % sonometri::kMaxRingChunks62Days;
        cfg_.sd_synced_cnt   = prefs_.getUInt("sd_cnt", 0u);
        cfg_.cloud_synced_id = prefs_.getULong64("cld_sync_id", 0ULL);
        cfg_.mic_profile_id  = prefs_.getUChar("mic_prof", static_cast<uint8_t>(sonometri::MicProfile::kMic0m));
        cfg_.cal_profile_id  = prefs_.getUChar("cal_prof", static_cast<uint8_t>(sonometri::CalProfile::kNominalInmp441));
        cfg_.cal_offset_cdb  = static_cast<int16_t>(prefs_.getShort("cal_off", 0));
        cfg_.mic_sens_cdb    = static_cast<int16_t>(prefs_.getShort("mic_sens", -2600));

        // Persist incremented monotonic boot_session_id immediately
        prefs_.putUInt("boot_id", cfg_.boot_session_id);
        nvs_ready_ = true;
        refreshStats();
        return true;
    }

    bool mountLittleFsNoFormat() {
        // FLOW[BOOT-003]: Buka memori internal tanpa menghapus data lama
        // formatOnFail MUST remain false to protect existing field recordings!
        lfs_mounted_ = LittleFS.begin(false, "/littlefs", 10, kLfsPartitionLabel);
        if (lfs_mounted_) {
            lfs_total_bytes_ = static_cast<uint32_t>(LittleFS.totalBytes());
            lfs_used_bytes_  = static_cast<uint32_t>(LittleFS.usedBytes());
            // Ensure ring file exists without truncating existing data
            if (!LittleFS.exists(kLfsRingPath)) {
                File f = LittleFS.open(kLfsRingPath, FILE_WRITE);
                if (f) f.close();
            }
        }
        refreshStats();
        return lfs_mounted_;
    }

    // Explicit user-confirmed LittleFS format/mount (NEVER called automatically on boot!)
    bool formatAndMountLittleFsExplicit() {
        LittleFS.end();
        lfs_mounted_ = LittleFS.begin(true, "/littlefs", 10, kLfsPartitionLabel);
        if (lfs_mounted_) {
            lfs_total_bytes_ = static_cast<uint32_t>(LittleFS.totalBytes());
            lfs_used_bytes_  = static_cast<uint32_t>(LittleFS.usedBytes());
            File f = LittleFS.open(kLfsRingPath, FILE_WRITE);
            if (f) f.close();
            cfg_.next_ring_slot = 0u;
            cfg_.total_chunks   = 0u;
            if (nvs_ready_) {
                prefs_.putUInt("next_slot", 0u);
                prefs_.putUInt("tot_chk", 0u);
            }
        }
        refreshStats();
        return lfs_mounted_;
    }

    void acknowledgeCloudSync(uint64_t up_to_record_id) {
        if (up_to_record_id > cfg_.cloud_synced_id) {
            cfg_.cloud_synced_id = up_to_record_id;
            if (nvs_ready_) {
                prefs_.putULong64("cld_sync_id", cfg_.cloud_synced_id);
            }
            refreshStats();
        }
    }

    bool tryMountSdCardNoFormat() {
#if SONOMETRI_ENABLE_SDMMC
        if (sd_mounted_) return true;
        SD_MMC.end();
        if (!SD_MMC.setPins(sonometri_pins::kSdClkPin,
                            sonometri_pins::kSdCmdPin,
                            sonometri_pins::kSdD0Pin)) {
            sd_mounted_ = false;
            refreshStats();
            return false;
        }
        // mode1bit=true, format_if_mount_failed=false (NEVER auto-format user microSD!)
        if (!SD_MMC.begin("/sdcard", true, false)) {
            sd_mounted_ = false;
            refreshStats();
            return false;
        }
        const uint8_t card_type = SD_MMC.cardType();
        if (card_type == CARD_NONE) {
            SD_MMC.end();
            sd_mounted_ = false;
            refreshStats();
            return false;
        }
        if (!SD_MMC.exists(kSdMirrorDir)) {
            SD_MMC.mkdir(kSdMirrorDir);
        }
        sd_mounted_     = true;
        sd_write_error_ = false;
        sd_total_bytes_ = SD_MMC.totalBytes();
        sd_used_bytes_  = SD_MMC.usedBytes();
        sd_full_        = (sd_total_bytes_ > sd_used_bytes_)
                              ? ((sd_total_bytes_ - sd_used_bytes_) < (64ULL * 1024ULL))
                              : true;
        refreshStats();
        return true;
#else
        sd_mounted_ = false;
        refreshStats();
        return false;
#endif
    }

    void saveCalibrationAndMicProfile(uint8_t mic_prof, uint8_t cal_prof, int16_t offset_cdb) {
        cfg_.mic_profile_id = mic_prof;
        cfg_.cal_profile_id = cal_prof;
        cfg_.cal_offset_cdb = offset_cdb;
        if (nvs_ready_) {
            prefs_.putUChar("mic_prof", cfg_.mic_profile_id);
            prefs_.putUChar("cal_prof", cfg_.cal_profile_id);
            prefs_.putShort("cal_off", cfg_.cal_offset_cdb);
        }
    }

    void markQueueOverflow() {
        queue_overflowed_ = true;
        refreshStats();
    }

    const PersistedConfig& config() const { return cfg_; }
    const char* nodeId() const { return node_id_; }

    // Append a finalized 10 s record to the RAM chunk buffer.
    // Flushes to LittleFS automatically every 60 records (10 minutes).
    bool appendRecord10s(const sonometri::RegularRecord10s& in_rec,
                         uint32_t mono_now_s,
                         uint32_t utc_now_s,
                         bool utc_valid,
                         uint8_t active_chunk_flags) {
        if (buf_count_ == 0u) {
            buf_first_rec_id_ = cfg_.next_record_id;
            buf_base_mono_s_  = mono_now_s;
            buf_base_utc_s_   = utc_valid ? utc_now_s : 0u;
            buf_chunk_flags_  = active_chunk_flags | (utc_valid ? sonometri::kChunkFlagUtcAnchored : 0u);
        }
        sonometri::RegularRecord10s rec = in_rec;
        rec.record_id = cfg_.next_record_id++;
        if (nvs_ready_) {
            // Keep monotonic record_id counter ahead of RAM buffer to guarantee zero duplicates on power loss
            prefs_.putULong64("next_rec", cfg_.next_record_id);
        }
        buf_recs_[buf_count_++] = rec;
        if (buf_count_ >= sonometri::kRecordsPerChunk) {
            return flushActiveChunk(false);
        }
        refreshStats();
        return true;
    }

    // Flush active chunk (full 60 records or partial controlled stop/sync flush)
    bool flushActiveChunk(bool partial_flush) {
        if (buf_count_ == 0u) return true;
        if (!lfs_mounted_) {
            refreshStats();
            return false;
        }

        sonometri::ChunkHeader hdr{};
        hdr.format_version  = sonometri::kFormatVersion;
        hdr.record_count    = buf_count_;
        hdr.mic_profile_id  = cfg_.mic_profile_id;
        hdr.cal_profile_id  = cfg_.cal_profile_id;
        hdr.node_id_hash    = node_id_hash_;
        hdr.boot_session_id = cfg_.boot_session_id;
        hdr.first_record_id = buf_first_rec_id_;
        hdr.base_utc_s      = buf_base_utc_s_;
        hdr.base_mono_s     = buf_base_mono_s_;
        hdr.cal_offset_cdb  = cfg_.cal_offset_cdb;
        hdr.mic_sens_cdb    = cfg_.mic_sens_cdb;
        hdr.chunk_flags     = buf_chunk_flags_ | (partial_flush ? sonometri::kChunkFlagPartialFlush : 0u);

        memset(wire_buf_, 0, sizeof(wire_buf_));
        const size_t encoded_len = sonometri_codec::encodeChunk(hdr, buf_recs_, wire_buf_, sizeof(wire_buf_));
        if (encoded_len == 0u) {
            ++verify_failures_;
            refreshStats();
            return false;
        }

        const uint32_t slot = cfg_.next_ring_slot % sonometri::kMaxRingChunks62Days;
        if (!writeAndVerifyLittleFsSlot(slot, wire_buf_, encoded_len)) {
            ++verify_failures_;
            refreshStats();
            return false;
        }

        cfg_.next_ring_slot = (slot + 1u) % sonometri::kMaxRingChunks62Days;
        ++cfg_.total_chunks;
        if (nvs_ready_) {
            prefs_.putUInt("next_slot", cfg_.next_ring_slot);
            prefs_.putUInt("tot_chk", cfg_.total_chunks);
        }
        buf_count_ = 0u;
        lfs_used_bytes_ = static_cast<uint32_t>(LittleFS.usedBytes());
        refreshStats();
        return true;
    }

    // Asynchronous deduplicated microSD copy & retry/backfill worker (called on Core 1 writer task)
    void serviceSdMirror(uint32_t now_ms) {
#if SONOMETRI_ENABLE_SDMMC
        const uint32_t pending = computePendingSdChunks();
        if (pending == 0u) {
            refreshStats();
            return;
        }

        // Decision: microSD siap & ruang cukup?
        if (!sd_mounted_ || sd_full_ || sd_write_error_) {
            // FLOW[ERR-002]: Pertahankan data di memori internal saat kartu microSD bermasalah
            // LittleFS tetap utuh; tandai status TERTUNDA/GAGAL dan tunggu interval retry.
            if (now_ms - last_sd_retry_ms_ < 5000u) {
                refreshStats();
                return;
            }
            // FLOW[ERR-003]: Coba sambung ulang dan salin data tertunda saat kartu microSD pulih
            last_sd_retry_ms_ = now_ms;
            ++sd_retry_count_;
            if (!tryMountSdCardNoFormat() || sd_full_) {
                refreshStats();
                return;
            }
        }

        // Copy up to 4 pending chunks per cycle so writer task stays responsive
        for (uint8_t batch = 0u; batch < 4u && computePendingSdChunks() > 0u; ++batch) {
            if (!mirrorNextPendingChunkToSd()) {
                // On write error or SD full, LittleFS data stays intact and next cycle retries
                break;
            }
        }
        refreshStats();
#else
        (void)now_ms;
#endif
    }

    // Stream all persisted LittleFS chunks (+ RAM buffer) as RFC 4180 CSV without server dependency
    size_t streamCsv10s(Print& out, uint32_t max_rows = 2000u) {
        out.println("node_id,boot_session_id,record_id,time_source,interval_start_utc_iso,interval_start_s,effective_duration_s,sample_count,laeq_10s_dba,lzeq_10s_dbz,dom_hz,quality_status,flags_hex,mic_profile,cal_profile,cal_offset_db,sd_synced");
        size_t emitted = 0u;

        if (lfs_mounted_ && cfg_.total_chunks > 0u) {
            const uint32_t stored_chunks = (cfg_.total_chunks < sonometri::kMaxRingChunks62Days)
                                               ? cfg_.total_chunks
                                               : sonometri::kMaxRingChunks62Days;
            const uint32_t oldest_slot = (cfg_.total_chunks < sonometri::kMaxRingChunks62Days)
                                             ? 0u
                                             : cfg_.next_ring_slot;
            // Start from most recent chunks if max_rows limits output
            const uint32_t max_chunks_needed = (max_rows + sonometri::kRecordsPerChunk - 1u) / sonometri::kRecordsPerChunk;
            const uint32_t skip_chunks = (stored_chunks > max_chunks_needed) ? (stored_chunks - max_chunks_needed) : 0u;

            File f = LittleFS.open(kLfsRingPath, FILE_READ);
            if (f) {
                sonometri::ChunkHeader hdr{};
                sonometri::RegularRecord10s recs[sonometri::kRecordsPerChunk];
                for (uint32_t i = skip_chunks; i < stored_chunks && emitted < max_rows; ++i) {
                    const uint32_t slot = (oldest_slot + i) % sonometri::kMaxRingChunks62Days;
                    const size_t offset = static_cast<size_t>(slot) * sonometri::kFullChunkBytes;
                    if (!f.seek(offset, SeekSet)) continue;
                    const size_t rd = f.read(read_buf_, sonometri::kFullChunkBytes);
                    if (rd < sonometri::kChunkHeaderBytes + sonometri::kRecordPayloadBytes + sonometri::kChunkCrcBytes) continue;
                    if (!sonometri_codec::decodeChunk(read_buf_, rd, hdr, recs, sonometri::kRecordsPerChunk)) continue;

                    for (uint8_t r = 0u; r < hdr.record_count && emitted < max_rows; ++r) {
                        const bool synced = (recs[r].record_id <= cfg_.sd_synced_id);
                        emitCsvRow(out, hdr, recs[r], synced);
                        ++emitted;
                    }
                }
                f.close();
            }
        }

        // Also include records currently buffered in RAM (not yet full 60-record chunk)
        if (buf_count_ > 0u && emitted < max_rows) {
            sonometri::ChunkHeader ram_hdr{};
            ram_hdr.boot_session_id = cfg_.boot_session_id;
            ram_hdr.mic_profile_id  = cfg_.mic_profile_id;
            ram_hdr.cal_profile_id  = cfg_.cal_profile_id;
            ram_hdr.cal_offset_cdb  = cfg_.cal_offset_cdb;
            for (uint8_t r = 0u; r < buf_count_ && emitted < max_rows; ++r) {
                emitCsvRow(out, ram_hdr, buf_recs_[r], false);
                ++emitted;
            }
        }
        return emitted;
    }

    // Read the most recent records directly from LittleFS flash (/snm1_ring.bin) + RAM buffer
    size_t readRecentRecords(FlashRecordView* out, size_t max_count) {
        if (!out || max_count == 0u) return 0u;
        size_t count = 0u;

        auto pushRow = [&](const sonometri::ChunkHeader& h, const sonometri::RegularRecord10s& r, bool from_flash) {
            FlashRecordView v{};
            v.boot_session_id  = h.boot_session_id;
            v.record_id        = r.record_id;
            v.interval_start_s = r.interval_start_s;
            v.sample_count     = r.sample_count;
            v.laeq_db          = (r.laeq_10s_cdb != sonometri::kSentinelInvalidCentiDb)
                                     ? (static_cast<float>(r.laeq_10s_cdb) * 0.01f)
                                     : -120.0f;
            v.lzeq_db          = (r.lzeq_10s_cdb != sonometri::kSentinelInvalidCentiDb)
                                     ? (static_cast<float>(r.lzeq_10s_cdb) * 0.01f)
                                     : -120.0f;
            v.dom_hz           = r.dom_hz;
            v.flags            = r.flags;
            v.from_flash       = from_flash;
            if (count < max_count) {
                out[count++] = v;
            } else {
                memmove(out, out + 1, (max_count - 1u) * sizeof(FlashRecordView));
                out[max_count - 1u] = v;
            }
        };

        if (lfs_mounted_ && cfg_.total_chunks > 0u) {
            const uint32_t stored_chunks = (cfg_.total_chunks < sonometri::kMaxRingChunks62Days)
                                               ? cfg_.total_chunks
                                               : sonometri::kMaxRingChunks62Days;
            const uint32_t oldest_slot = (cfg_.total_chunks < sonometri::kMaxRingChunks62Days)
                                             ? 0u
                                             : cfg_.next_ring_slot;
            const uint32_t max_chunks_needed = (static_cast<uint32_t>(max_count) + sonometri::kRecordsPerChunk - 1u)
                                                   / sonometri::kRecordsPerChunk + 1u;
            const uint32_t skip_chunks = (stored_chunks > max_chunks_needed) ? (stored_chunks - max_chunks_needed) : 0u;

            File f = LittleFS.open(kLfsRingPath, FILE_READ);
            if (f) {
                sonometri::ChunkHeader hdr{};
                sonometri::RegularRecord10s recs[sonometri::kRecordsPerChunk];
                for (uint32_t i = skip_chunks; i < stored_chunks; ++i) {
                    const uint32_t slot = (oldest_slot + i) % sonometri::kMaxRingChunks62Days;
                    const size_t offset = static_cast<size_t>(slot) * sonometri::kFullChunkBytes;
                    if (!f.seek(offset, SeekSet)) continue;
                    const size_t rd = f.read(read_buf_, sonometri::kFullChunkBytes);
                    if (rd < sonometri::kChunkHeaderBytes + sonometri::kRecordPayloadBytes + sonometri::kChunkCrcBytes) continue;
                    if (!sonometri_codec::decodeChunk(read_buf_, rd, hdr, recs, sonometri::kRecordsPerChunk)) continue;
                    for (uint8_t r = 0u; r < hdr.record_count; ++r) {
                        pushRow(hdr, recs[r], true);
                    }
                }
                f.close();
            }
        }

        if (buf_count_ > 0u) {
            sonometri::ChunkHeader ram_hdr{};
            ram_hdr.boot_session_id = cfg_.boot_session_id;
            for (uint8_t r = 0u; r < buf_count_; ++r) {
                pushRow(ram_hdr, buf_recs_[r], false);
            }
        }
        return count;
    }

    // Read unsynced flash records (record_id > after_rec_id) in chronological order for cloud backfill
    size_t readUnsyncedFlashRecords(uint64_t after_rec_id, FlashRecordView* out, size_t max_count) {
        if (!out || max_count == 0u || !lfs_mounted_ || cfg_.total_chunks == 0u) return 0u;
        size_t count = 0u;
        const uint32_t stored_chunks = (cfg_.total_chunks < sonometri::kMaxRingChunks62Days)
                                           ? cfg_.total_chunks
                                           : sonometri::kMaxRingChunks62Days;
        const uint32_t oldest_slot = (cfg_.total_chunks < sonometri::kMaxRingChunks62Days)
                                         ? 0u
                                         : cfg_.next_ring_slot;
        File f = LittleFS.open(kLfsRingPath, FILE_READ);
        if (!f) return 0u;

        sonometri::ChunkHeader hdr{};
        sonometri::RegularRecord10s recs[sonometri::kRecordsPerChunk];
        for (uint32_t i = 0u; i < stored_chunks && count < max_count; ++i) {
            const uint32_t slot = (oldest_slot + i) % sonometri::kMaxRingChunks62Days;
            const size_t offset = static_cast<size_t>(slot) * sonometri::kFullChunkBytes;
            if (!f.seek(offset, SeekSet)) continue;
            const size_t rd = f.read(read_buf_, sonometri::kFullChunkBytes);
            if (rd < sonometri::kChunkHeaderBytes + sonometri::kRecordPayloadBytes + sonometri::kChunkCrcBytes) continue;
            if (!sonometri_codec::decodeChunk(read_buf_, rd, hdr, recs, sonometri::kRecordsPerChunk)) continue;
            const uint64_t last_in_chunk = hdr.first_record_id + static_cast<uint64_t>(hdr.record_count) - 1ULL;
            if (last_in_chunk <= after_rec_id) continue;
            for (uint8_t r = 0u; r < hdr.record_count && count < max_count; ++r) {
                if (recs[r].record_id <= after_rec_id) continue;
                FlashRecordView v{};
                v.boot_session_id  = hdr.boot_session_id;
                v.record_id        = recs[r].record_id;
                v.interval_start_s = recs[r].interval_start_s;
                v.sample_count     = recs[r].sample_count;
                v.laeq_db          = (recs[r].laeq_10s_cdb != sonometri::kSentinelInvalidCentiDb)
                                         ? (static_cast<float>(recs[r].laeq_10s_cdb) * 0.01f)
                                         : -120.0f;
                v.lzeq_db          = (recs[r].lzeq_10s_cdb != sonometri::kSentinelInvalidCentiDb)
                                         ? (static_cast<float>(recs[r].lzeq_10s_cdb) * 0.01f)
                                         : -120.0f;
                v.dom_hz           = recs[r].dom_hz;
                v.flags            = recs[r].flags;
                v.from_flash       = true;
                out[count++] = v;
            }
        }
        f.close();
        return count;
    }

    StorageStats stats() const { return stats_; }

private:
    bool writeAndVerifyLittleFsSlot(uint32_t slot, const uint8_t* data, size_t encoded_len) {
        // FLOW[STO-003]: Simpan paket data ke memori internal untuk riwayat 62 hari
        const size_t offset = static_cast<size_t>(slot) * sonometri::kFullChunkBytes;
        File f = LittleFS.open(kLfsRingPath, "r+");
        if (!f) {
            f = LittleFS.open(kLfsRingPath, FILE_WRITE);
        }
        if (!f) return false;

        if (!f.seek(offset, SeekSet)) {
            f.close();
            return false;
        }
        const size_t written = f.write(data, sonometri::kFullChunkBytes);
        f.flush();

        // FLOW[STO-005]: Baca ulang paket data untuk memastikan tidak rusak
        bool verified = false;
        if (written == sonometri::kFullChunkBytes && f.seek(offset, SeekSet)) {
            const size_t rd = f.read(verify_buf_, sonometri::kFullChunkBytes);
            sonometri::ChunkHeader vhdr{};
            sonometri::RegularRecord10s vrecs[sonometri::kRecordsPerChunk];
            if (rd == sonometri::kFullChunkBytes &&
                memcmp(verify_buf_, data, encoded_len) == 0 &&
                sonometri_codec::decodeChunk(verify_buf_, encoded_len, vhdr, vrecs, sonometri::kRecordsPerChunk)) {
                verified = true;
            }
        }
        f.close();
        return verified;
    }

#if SONOMETRI_ENABLE_SDMMC
    uint32_t computePendingSdChunks() const {
        if (cfg_.total_chunks <= cfg_.sd_synced_cnt) return 0u;
        const uint32_t diff = cfg_.total_chunks - cfg_.sd_synced_cnt;
        return (diff > sonometri::kMaxRingChunks62Days) ? sonometri::kMaxRingChunks62Days : diff;
    }

    bool mirrorNextPendingChunkToSd() {
        // FLOW[STO-004]: Salin paket data baru ke kartu microSD tanpa menggandakan
        const uint32_t slot = cfg_.sd_synced_slot % sonometri::kMaxRingChunks62Days;
        const size_t offset = static_cast<size_t>(slot) * sonometri::kFullChunkBytes;

        File lfs_f = LittleFS.open(kLfsRingPath, FILE_READ);
        if (!lfs_f || !lfs_f.seek(offset, SeekSet)) {
            if (lfs_f) lfs_f.close();
            return false;
        }
        const size_t rd = lfs_f.read(read_buf_, sonometri::kFullChunkBytes);
        lfs_f.close();

        sonometri::ChunkHeader hdr{};
        sonometri::RegularRecord10s recs[sonometri::kRecordsPerChunk];
        if (rd != sonometri::kFullChunkBytes ||
            !sonometri_codec::decodeChunk(read_buf_, rd, hdr, recs, sonometri::kRecordsPerChunk)) {
            return false;
        }

        const uint64_t chunk_last_rec_id = hdr.first_record_id + static_cast<uint64_t>(hdr.record_count) - 1ULL;
        // Deduplication guard: skip physical append if record range already synced to SD
        if (chunk_last_rec_id <= cfg_.sd_synced_id) {
            cfg_.sd_synced_slot = (slot + 1u) % sonometri::kMaxRingChunks62Days;
            ++cfg_.sd_synced_cnt;
            if (nvs_ready_) {
                prefs_.putUInt("sd_slot", cfg_.sd_synced_slot);
                prefs_.putUInt("sd_cnt", cfg_.sd_synced_cnt);
            }
            return true;
        }

        sd_total_bytes_ = SD_MMC.totalBytes();
        sd_used_bytes_  = SD_MMC.usedBytes();
        if (sd_total_bytes_ <= sd_used_bytes_ || (sd_total_bytes_ - sd_used_bytes_) < (64ULL * 1024ULL)) {
            sd_full_ = true;
            return false;
        }
        sd_full_ = false;

        File sd_f = SD_MMC.open(kSdMirrorPath, FILE_APPEND);
        if (!sd_f) {
            sd_write_error_ = true;
            sd_mounted_     = false;
            SD_MMC.end();
            return false;
        }
        const size_t start_pos = sd_f.position();
        const size_t wr = sd_f.write(read_buf_, sonometri::kFullChunkBytes);
        sd_f.flush();
        sd_f.close();

        if (wr != sonometri::kFullChunkBytes) {
            sd_write_error_ = true;
            sd_mounted_     = false;
            SD_MMC.end();
            return false;
        }

        // Read-back CRC32 verification on SD copy before advancing cursor
        File sd_v = SD_MMC.open(kSdMirrorPath, FILE_READ);
        bool sd_verified = false;
        if (sd_v && sd_v.seek(start_pos, SeekSet)) {
            const size_t vrd = sd_v.read(verify_buf_, sonometri::kFullChunkBytes);
            sonometri::ChunkHeader vhdr{};
            sonometri::RegularRecord10s vrecs[sonometri::kRecordsPerChunk];
            if (vrd == sonometri::kFullChunkBytes &&
                memcmp(verify_buf_, read_buf_, sonometri::kFullChunkBytes) == 0 &&
                sonometri_codec::decodeChunk(verify_buf_, vrd, vhdr, vrecs, sonometri::kRecordsPerChunk)) {
                sd_verified = true;
            }
        }
        if (sd_v) sd_v.close();

        if (!sd_verified) {
            ++verify_failures_;
            sd_write_error_ = true;
            return false;
        }

        // FLOW[STO-006]: Catat nomor data terakhir yang sudah tersalin ke kartu microSD
        cfg_.sd_synced_id   = chunk_last_rec_id;
        cfg_.sd_synced_slot = (slot + 1u) % sonometri::kMaxRingChunks62Days;
        ++cfg_.sd_synced_cnt;
        sd_write_error_ = false;
        if (nvs_ready_) {
            prefs_.putULong64("sd_sync_id", cfg_.sd_synced_id);
            prefs_.putUInt("sd_slot", cfg_.sd_synced_slot);
            prefs_.putUInt("sd_cnt", cfg_.sd_synced_cnt);
        }
        return true;
    }
#endif

    void emitCsvRow(Print& out,
                    const sonometri::ChunkHeader& hdr,
                    const sonometri::RegularRecord10s& rec,
                    bool sd_synced) const {
        const bool utc_ok = (rec.flags & sonometri::kFlagUtcValid) != 0u;
        char iso_buf[28] = "";
        if (utc_ok && rec.interval_start_s >= static_cast<uint32_t>(sonometri::kMinValidUtcEpochS)) {
            const time_t t = static_cast<time_t>(rec.interval_start_s);
            struct tm tm_utc{};
            gmtime_r(&t, &tm_utc);
            snprintf(iso_buf, sizeof(iso_buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                     tm_utc.tm_year + 1900, tm_utc.tm_mon + 1, tm_utc.tm_mday,
                     tm_utc.tm_hour, tm_utc.tm_min, tm_utc.tm_sec);
        }
        const float eff_dur = static_cast<float>(rec.sample_count) / static_cast<float>(sonometri::kSampleRateHz);
        char la_buf[16] = "";
        char lz_buf[16] = "";
        if (rec.laeq_10s_cdb != sonometri::kSentinelInvalidCentiDb) {
            snprintf(la_buf, sizeof(la_buf), "%.2f", static_cast<float>(rec.laeq_10s_cdb) * 0.01f);
        }
        if (rec.lzeq_10s_cdb != sonometri::kSentinelInvalidCentiDb) {
            snprintf(lz_buf, sizeof(lz_buf), "%.2f", static_cast<float>(rec.lzeq_10s_cdb) * 0.01f);
        }
        char dom_buf[16] = "UNKNOWN";
        if (rec.dom_hz != sonometri::kSentinelUnknownDomHz && (rec.flags & sonometri::kFlagDomValid) != 0u) {
            snprintf(dom_buf, sizeof(dom_buf), "%u", static_cast<unsigned>(rec.dom_hz));
        }

        char line[256];
        snprintf(line, sizeof(line),
                 "%s,%lu,%llu,%s,%s,%lu,%.3f,%lu,%s,%s,%s,%s,0x%02X,%s,%s,%.2f,%u",
                 node_id_,
                 static_cast<unsigned long>(hdr.boot_session_id),
                 static_cast<unsigned long long>(rec.record_id),
                 utc_ok ? "UTC_NTP" : "UPTIME_MONO",
                 iso_buf,
                 static_cast<unsigned long>(rec.interval_start_s),
                 eff_dur,
                 static_cast<unsigned long>(rec.sample_count),
                 la_buf,
                 lz_buf,
                 dom_buf,
                 sonometri::qualityStatusName(rec.flags, rec.sample_count),
                 static_cast<unsigned>(rec.flags),
                 sonometri::micProfileName(hdr.mic_profile_id),
                 sonometri::calProfileName(hdr.cal_profile_id),
                 static_cast<float>(hdr.cal_offset_cdb) * 0.01f,
                 sd_synced ? 1u : 0u);
        out.println(line);
    }

    void refreshStats() {
        stats_.lfs_mounted        = lfs_mounted_;
        stats_.sd_mounted         = sd_mounted_;
        stats_.sd_full            = sd_full_;
        stats_.sd_write_error     = sd_write_error_;
        stats_.queue_overflowed   = queue_overflowed_;
        stats_.boot_session_id    = cfg_.boot_session_id;
        stats_.next_record_id     = cfg_.next_record_id;
        stats_.next_ring_slot     = cfg_.next_ring_slot;
        stats_.total_chunks_saved = cfg_.total_chunks;
        stats_.buffered_in_ram    = buf_count_;
        stats_.sd_synced_rec_id   = cfg_.sd_synced_id;
        stats_.sd_synced_chunks   = cfg_.sd_synced_cnt;
        stats_.sd_retry_count     = sd_retry_count_;
        stats_.cloud_synced_rec_id = cfg_.cloud_synced_id;
        stats_.verify_failures    = verify_failures_;
        stats_.lfs_total_bytes    = lfs_total_bytes_;
        stats_.lfs_used_bytes     = lfs_used_bytes_;
        stats_.sd_total_bytes     = sd_total_bytes_;
        stats_.sd_used_bytes      = sd_used_bytes_;
#if SONOMETRI_ENABLE_SDMMC
        stats_.sd_pending_chunks  = computePendingSdChunks();
#else
        stats_.sd_pending_chunks  = 0u;
#endif

        if (queue_overflowed_) {
            stats_.health = sonometri::StorageHealth::kOverflow;
        } else if (!lfs_mounted_ || verify_failures_ > 0u || sd_write_error_) {
            stats_.health = sonometri::StorageHealth::kFailed;
        } else if (stats_.sd_enabled_build && (!sd_mounted_ || sd_full_ || stats_.sd_pending_chunks > 0u)) {
            stats_.health = sonometri::StorageHealth::kPending;
        } else {
            stats_.health = sonometri::StorageHealth::kHealthy;
        }
    }

    Preferences     prefs_{};
    bool            nvs_ready_        = false;
    char            node_id_[32]      = "SONOMETRI-ESP32S3-01";
    uint32_t        node_id_hash_     = 0u;
    PersistedConfig cfg_{};

    bool     lfs_mounted_      = false;
    bool     sd_mounted_       = false;
    bool     sd_full_          = false;
    bool     sd_write_error_   = false;
    bool     queue_overflowed_ = false;
    uint32_t sd_retry_count_   = 0u;
    uint32_t last_sd_retry_ms_ = 0u;
    uint32_t verify_failures_  = 0u;
    uint32_t lfs_total_bytes_  = 0u;
    uint32_t lfs_used_bytes_   = 0u;
    uint64_t sd_total_bytes_   = 0u;
    uint64_t sd_used_bytes_    = 0u;

    sonometri::RegularRecord10s buf_recs_[sonometri::kRecordsPerChunk]{};
    uint8_t  buf_count_        = 0u;
    uint64_t buf_first_rec_id_ = 1u;
    uint32_t buf_base_mono_s_  = 0u;
    uint32_t buf_base_utc_s_   = 0u;
    uint8_t  buf_chunk_flags_  = 0u;

    uint8_t wire_buf_[sonometri::kFullChunkBytes]{};
    uint8_t read_buf_[sonometri::kFullChunkBytes]{};
    uint8_t verify_buf_[sonometri::kFullChunkBytes]{};

    StorageStats stats_{};
};

} // namespace sonometri_storage
