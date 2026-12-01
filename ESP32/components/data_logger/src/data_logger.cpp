#include "data_logger.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <sstream>

#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <unistd.h>
static const char* kTag = "data_logger";
#endif

namespace suara {
namespace logger {

uint32_t computeCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

uint32_t DataLogger::computeRecordCrc(const JournalRecord& rec) {
    const size_t payload_len = offsetof(JournalRecord, crc32);
    return computeCrc32(reinterpret_cast<const uint8_t*>(&rec), payload_len);
}

bool DataLogger::verifyRecordCrc(const JournalRecord& rec) {
    if (rec.magic != kJournalMagic || rec.schema_version != kJournalSchemaVersion) {
        return false;
    }
    return rec.crc32 == computeRecordCrc(rec);
}

uint32_t DataLogger::computeCalBlobCrc(const CalibrationNvsBlob& blob) {
    const size_t payload_len = offsetof(CalibrationNvsBlob, crc32);
    return computeCrc32(reinterpret_cast<const uint8_t*>(&blob), payload_len);
}

bool DataLogger::verifyCalBlobCrc(const CalibrationNvsBlob& blob) {
    if (blob.magic != 0x43414C32u) return false;
    return blob.crc32 == computeCalBlobCrc(blob);
}

DataLogger::DataLogger(size_t max_ram_history)
    : max_ram_history_(max_ram_history > 8 ? max_ram_history : 8) {}

bool DataLogger::openJournal(const std::string& path, JournalRecoveryReport* report) {
    journal_path_ = path;
    recent_.clear();
    last_recovery_ = JournalRecoveryReport{};
    next_seq_ = 1;

    std::FILE* f = std::fopen(journal_path_.c_str(), "rb");
    if (!f) {
        // Create empty journal file
        std::FILE* nf = std::fopen(journal_path_.c_str(), "wb");
        if (!nf) {
            journal_open_ = false;
            return false;
        }
        std::fclose(nf);
        journal_open_ = true;
        if (report) *report = last_recovery_;
        return true;
    }

    // Stream through journal with O(max_ram_history_) bounded RAM — never load entire
    // flash file into an unbounded vector (prevents OOM boot-loops on long-running devices).
    std::vector<JournalRecord> ring(max_ram_history_);
    size_t ring_count = 0;
    size_t ring_write = 0;
    size_t valid_bytes = 0;
    JournalRecord rec{};
    while (true) {
        size_t nread = std::fread(&rec, 1, sizeof(JournalRecord), f);
        if (nread == 0) {
            break;
        }
        if (nread < sizeof(JournalRecord)) {
            last_recovery_.corrupted_or_truncated_records++;
            last_recovery_.truncated_tail_bytes += nread;
            break;
        }
        if (!verifyRecordCrc(rec)) {
            last_recovery_.corrupted_or_truncated_records++;
            last_recovery_.truncated_tail_bytes += sizeof(JournalRecord);
            // Count any remaining trailing garbage bytes after corrupted frame
            std::fseek(f, 0, SEEK_END);
            long total_sz = std::ftell(f);
            if (total_sz > static_cast<long>(valid_bytes)) {
                last_recovery_.truncated_tail_bytes = static_cast<size_t>(total_sz) - valid_bytes;
            }
            break;
        }
        valid_bytes += sizeof(JournalRecord);
        last_recovery_.valid_records++;
        last_recovery_.last_valid_seq = rec.seq;
        ring[ring_write] = rec;
        ring_write = (ring_write + 1) % max_ram_history_;
        if (ring_count < max_ram_history_) ring_count++;
    }
    std::fclose(f);

    // Unwrap bounded ring in chronological order into recent_
    recent_.reserve(ring_count);
    const size_t ring_start = (ring_count == max_ram_history_) ? ring_write : 0;
    for (size_t i = 0; i < ring_count; ++i) {
        recent_.push_back(ring[(ring_start + i) % max_ram_history_]);
    }

    // Compact/recover file with O(1) RAM if corrupted tail found or file grew > 256 KiB
    const bool needs_compact = (valid_bytes > 256u * 1024u);
    if (last_recovery_.corrupted_or_truncated_records > 0 || needs_compact) {
        std::string tmp_path = journal_path_ + ".recover.tmp";
        std::FILE* tf = std::fopen(tmp_path.c_str(), "wb");
        if (tf) {
            if (needs_compact) {
                for (const auto& r : recent_) {
                    std::fwrite(&r, sizeof(JournalRecord), 1, tf);
                }
            } else {
                std::FILE* sf = std::fopen(journal_path_.c_str(), "rb");
                if (sf) {
                    size_t remaining = valid_bytes;
                    while (remaining >= sizeof(JournalRecord)) {
                        if (std::fread(&rec, 1, sizeof(JournalRecord), sf) != sizeof(JournalRecord)) {
                            break;
                        }
                        std::fwrite(&rec, sizeof(JournalRecord), 1, tf);
                        remaining -= sizeof(JournalRecord);
                    }
                    std::fclose(sf);
                }
            }
            std::fflush(tf);
            std::fclose(tf);
            std::remove(journal_path_.c_str());
            if (std::rename(tmp_path.c_str(), journal_path_.c_str()) != 0) {
                last_recovery_.recovered_cleanly = false;
            }
        } else {
            last_recovery_.recovered_cleanly = false;
        }
    }

    next_seq_ = last_recovery_.last_valid_seq + 1;
    journal_open_ = true;
    if (report) *report = last_recovery_;
    return true;
}

void DataLogger::closeJournal() {
    journal_open_ = false;
}

bool DataLogger::append(JournalRecord rec) {
    rec.magic = kJournalMagic;
    rec.schema_version = kJournalSchemaVersion;
    if (rec.seq == 0) {
        rec.seq = next_seq_++;
    } else if (rec.seq >= next_seq_) {
        next_seq_ = rec.seq + 1;
    }
    rec.crc32 = computeRecordCrc(rec);

    if (journal_open_ && !journal_path_.empty()) {
        std::FILE* f = std::fopen(journal_path_.c_str(), "ab");
        if (!f) {
            write_failures_++;
            return false;
        }
        const size_t written = std::fwrite(&rec, sizeof(JournalRecord), 1, f);
        std::fflush(f);
#ifdef ESP_PLATFORM
        fsync(fileno(f));
#endif
        std::fclose(f);
        if (written != 1) {
            write_failures_++;
            return false;
        }
    }

    if (recent_.size() >= max_ram_history_) {
        recent_.erase(recent_.begin());
    }
    recent_.push_back(rec);
    total_appended_++;
    return true;
}

std::string DataLogger::exportCsv() const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "seq,timestamp_ms,interval_s,laeq_db,lzeq_db,lceq_db,laf_db,las_db,lcpeak_db,"
           "l10_db,l50_db,l90_db,l95_db,uncertainty_db,quality_flags,gps_valid,lat,lon,cal_profile_id\n";
    auto emitFloat = [&](float v, bool valid) {
        if (valid && std::isfinite(v)) oss << v;
    };
    for (const auto& r : recent_) {
        oss << r.seq << "," << r.timestamp_ms << "," << r.interval_s << ",";
        emitFloat(r.laeq_db, (r.valid_mask & 0x01u) != 0); oss << ",";
        emitFloat(r.lzeq_db, (r.valid_mask & 0x02u) != 0); oss << ",";
        emitFloat(r.lceq_db, (r.valid_mask & 0x04u) != 0); oss << ",";
        emitFloat(r.laf_db,  (r.valid_mask & 0x08u) != 0); oss << ",";
        emitFloat(r.las_db,  (r.valid_mask & 0x08u) != 0); oss << ",";
        emitFloat(r.lcpeak_db, (r.valid_mask & 0x10u) != 0); oss << ",";
        emitFloat(r.l10_db, std::isfinite(r.l10_db)); oss << ",";
        emitFloat(r.l50_db, std::isfinite(r.l50_db)); oss << ",";
        emitFloat(r.l90_db, std::isfinite(r.l90_db)); oss << ",";
        emitFloat(r.l95_db, std::isfinite(r.l95_db)); oss << ",";
        emitFloat(r.uncertainty_db, std::isfinite(r.uncertainty_db)); oss << ",";
        oss << r.quality_flags << "," << static_cast<int>(r.gps_valid) << ",";
        if (r.gps_valid) {
            oss << std::setprecision(6) << r.lat_deg << "," << r.lon_deg << std::setprecision(2);
        } else {
            oss << ",";
        }
        oss << "," << std::string(r.cal_profile_id, strnlen(r.cal_profile_id, sizeof(r.cal_profile_id))) << "\n";
    }
    return oss.str();
}

std::string DataLogger::exportJson() const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    auto emitFloat = [&](float v, bool valid) {
        if (valid && std::isfinite(v)) oss << v;
        else oss << "null";
    };
    oss << "{\"schema_version\":" << kJournalSchemaVersion
        << ",\"count\":" << recent_.size() << ",\"records\":[";
    for (size_t i = 0; i < recent_.size(); ++i) {
        const auto& r = recent_[i];
        if (i > 0) oss << ",";
        oss << "{\"seq\":" << r.seq
            << ",\"timestamp_ms\":" << r.timestamp_ms
            << ",\"interval_s\":" << r.interval_s
            << ",\"laeq\":"; emitFloat(r.laeq_db, (r.valid_mask & 0x01u) != 0);
        oss << ",\"lzeq\":"; emitFloat(r.lzeq_db, (r.valid_mask & 0x02u) != 0);
        oss << ",\"lceq\":"; emitFloat(r.lceq_db, (r.valid_mask & 0x04u) != 0);
        oss << ",\"laf\":";  emitFloat(r.laf_db,  (r.valid_mask & 0x08u) != 0);
        oss << ",\"las\":";  emitFloat(r.las_db,  (r.valid_mask & 0x08u) != 0);
        oss << ",\"lcpeak\":"; emitFloat(r.lcpeak_db, (r.valid_mask & 0x10u) != 0);
        oss << ",\"quality_flags\":" << r.quality_flags
            << ",\"gps_valid\":" << (r.gps_valid ? "true" : "false")
            << ",\"cal_profile_id\":\""
            << std::string(r.cal_profile_id, strnlen(r.cal_profile_id, sizeof(r.cal_profile_id)))
            << "\"}";
    }
    oss << "]}";
    return oss.str();
}

bool DataLogger::saveCalibrationProfile(const CalibrationNvsBlob& blob_in,
                                        const std::string& host_fallback_path) {
    CalibrationNvsBlob blob = blob_in;
    blob.magic = 0x43414C32u;
    blob.crc32 = computeCalBlobCrc(blob);

#ifdef ESP_PLATFORM
    (void)host_fallback_path;
    nvs_handle_t handle;
    esp_err_t err = nvs_open_from_partition("cal_nvs", "suara_cal", NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        err = nvs_open("suara_cal", NVS_READWRITE, &handle);
    }
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "nvs_open cal failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_blob(handle, "active_cal", &blob, sizeof(blob));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err == ESP_OK;
#else
    if (host_fallback_path.empty()) return false;
    std::string tmp = host_fallback_path + ".tmp";
    std::FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    const bool ok = (std::fwrite(&blob, sizeof(blob), 1, f) == 1);
    std::fflush(f);
    std::fclose(f);
    if (!ok) {
        std::remove(tmp.c_str());
        return false;
    }
    std::remove(host_fallback_path.c_str());
    return std::rename(tmp.c_str(), host_fallback_path.c_str()) == 0;
#endif
}

bool DataLogger::loadCalibrationProfile(CalibrationNvsBlob& out_blob,
                                        const std::string& host_fallback_path) {
#ifdef ESP_PLATFORM
    (void)host_fallback_path;
    nvs_handle_t handle;
    esp_err_t err = nvs_open_from_partition("cal_nvs", "suara_cal", NVS_READONLY, &handle);
    if (err != ESP_OK) {
        err = nvs_open("suara_cal", NVS_READONLY, &handle);
    }
    if (err != ESP_OK) return false;
    size_t sz = sizeof(CalibrationNvsBlob);
    err = nvs_get_blob(handle, "active_cal", &out_blob, &sz);
    nvs_close(handle);
    if (err != ESP_OK || sz != sizeof(CalibrationNvsBlob)) return false;
    return verifyCalBlobCrc(out_blob);
#else
    if (host_fallback_path.empty()) return false;
    std::FILE* f = std::fopen(host_fallback_path.c_str(), "rb");
    if (!f) return false;
    const size_t nread = std::fread(&out_blob, sizeof(out_blob), 1, f);
    std::fclose(f);
    if (nread != 1) return false;
    return verifyCalBlobCrc(out_blob);
#endif
}

} // namespace logger
} // namespace suara
