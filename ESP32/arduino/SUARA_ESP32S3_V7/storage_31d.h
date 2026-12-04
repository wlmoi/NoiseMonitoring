#pragma once

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <stdint.h>
#include <stddef.h>

// ============================================================================
// SUARA V7 — 62-Day Persistent Local Storage with Deduplicated Sync
// ============================================================================
// Fixed 96-byte CRC32-protected binary record:
//   62 days @ 1-minute interval = 89,280 records * 96 B = 8,570,880 B (~8.17 MiB)
//   Fits comfortably inside 16 MiB Flash (9.87 MiB LittleFS partition, leaving 1.70 MiB
//   wear-leveling headroom) with zero internet required and monotonic sequence IDs.
// ============================================================================

namespace suara_store {

static constexpr uint32_t kRecordMagic      = 0x53555637u; // "SUV7"
static constexpr uint16_t kRecordVersion    = 7u;
static constexpr uint32_t kTarget62DayRecs  = 62u * 24u * 60u; // 89,280 (1-min intervals = exact 62 days)
static constexpr uint32_t kTarget31DayRecs  = kTarget62DayRecs; // Alias kept for API compatibility
static constexpr uint32_t kMaxRingRecords   = kTarget62DayRecs; // Auto-discard local records > 62 days (cloud keeps permanently!)

#pragma pack(push, 1)
struct MeasurementRecord96 {
    uint32_t magic;            // 4
    uint16_t version;          // 2
    uint16_t flags;            // 2  (bit0=mic_ok, bit1=cam_ok, bit2=ina219_ok, bit3=rtc_ok, bit4=clip)
    uint64_t seq;              // 8  monotonic sequence ID (deduplication key)
    uint64_t epoch_s;          // 8  UTC epoch seconds (or uptime seconds if RTC/NTP absent)
    float laeq_db;             // 4
    float lceq_db;             // 4
    float lzeq_db;             // 4
    float laf_max_db;          // 4
    float lc_peak_db;          // 4
    float laeq_no_moto_db;     // 4  selective reconstruction estimate (motorcycle muted)
    float laeq_no_heavy_db;    // 4  selective reconstruction estimate (heavy_vehicle muted)
    uint16_t cnt_motorcycle;   // 2
    uint16_t cnt_car;          // 2
    uint16_t cnt_truck;        // 2
    uint16_t cnt_heavy;        // 2
    uint8_t prob_motorcycle;   // 1  0..255 (Q8)
    uint8_t prob_car;          // 1
    uint8_t prob_truck;        // 1
    uint8_t prob_heavy;        // 1
    uint8_t prob_background;   // 1
    uint8_t prob_unknown;      // 1
    uint8_t active_mask;       // 1  bit0..3 vehicle acoustic activity
    uint8_t model_mode;        // 1  0=fallback, 1=avnet_v7_int8
    float bus_voltage_v;       // 4  INA219 voltage (0 if absent)
    float power_mw;            // 4  INA219 power mW (0 if absent)
    uint32_t reserved[4];      // 16 reserved for future V7 telemetry
    uint32_t crc32;            // 4  IEEE 802.3 CRC32 over bytes 0..91
};
#pragma pack(pop)

static_assert(sizeof(MeasurementRecord96) == 96, "MeasurementRecord96 must be exactly 96 bytes!");

inline uint32_t crc32Ieee(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

class Storage31Day {
public:
    bool begin(const char* path = "/suara_v7_31d.bin") {
        path_ = path;
        // Support BOTH "spiffs" (Default/LittleFS schemes) AND "ffat" (16M Flash 3MB APP / 9.9MB FATFS)
        if (!LittleFS.begin(true, "/littlefs", 10, "spiffs")) {
            if (!LittleFS.begin(true, "/littlefs", 10, "ffat")) {
                mounted_ = false;
                return false;
            }
        }
        mounted_ = true;

        prefs_.begin("suara_sync", false);
        last_synced_seq_ = prefs_.getULong64("sync_seq", 0);
        next_seq_ = prefs_.getULong64("next_seq", 1);
        total_records_ = prefs_.getULong("rec_cnt", 0);

        if (LittleFS.exists(path_)) {
            File f = LittleFS.open(path_, "r");
            if (f) {
                const size_t sz = f.size();
                total_records_ = static_cast<uint32_t>(sz / sizeof(MeasurementRecord96));
                if (total_records_ > 0) {
                    MeasurementRecord96 tail{};
                    f.seek((total_records_ - 1u) * sizeof(MeasurementRecord96));
                    if (f.read(reinterpret_cast<uint8_t*>(&tail), sizeof(tail)) == sizeof(tail) &&
                        verify(tail)) {
                        if (tail.seq >= next_seq_) next_seq_ = tail.seq + 1u;
                    }
                }
                f.close();
            }
        }
        return true;
    }

    static bool verify(const MeasurementRecord96& rec) {
        if (rec.magic != kRecordMagic || rec.version != kRecordVersion) return false;
        const uint32_t calc = crc32Ieee(reinterpret_cast<const uint8_t*>(&rec),
                                        offsetof(MeasurementRecord96, crc32));
        return calc == rec.crc32;
    }

    bool append(MeasurementRecord96 rec) {
        if (!mounted_) return false;
        rec.magic = kRecordMagic;
        rec.version = kRecordVersion;
        rec.seq = next_seq_++;
        rec.crc32 = crc32Ieee(reinterpret_cast<const uint8_t*>(&rec),
                              offsetof(MeasurementRecord96, crc32));

        // Ring slot index ensures bounded flash footprint (>31 days) without fragmentation
        const uint32_t slot = static_cast<uint32_t>((rec.seq - 1u) % kMaxRingRecords);
        File f = LittleFS.open(path_, LittleFS.exists(path_) ? "r+" : "w+");
        if (!f) return false;

        const size_t offset = static_cast<size_t>(slot) * sizeof(MeasurementRecord96);
        f.seek(offset);
        const size_t written = f.write(reinterpret_cast<const uint8_t*>(&rec), sizeof(rec));
        f.flush();
        f.close();

        if (written != sizeof(rec)) return false;
        if (total_records_ < kMaxRingRecords) ++total_records_;
        prefs_.putULong64("next_seq", next_seq_);
        prefs_.putULong("rec_cnt", total_records_);
        return true;
    }

    void acknowledgeSync(uint64_t seq) {
        if (seq > last_synced_seq_) {
            last_synced_seq_ = seq;
            prefs_.putULong64("sync_seq", last_synced_seq_);
        }
    }

    // Export up to max_count records with seq > after_seq as JSON array (zero-duplication sync)
    String exportSinceJson(uint64_t after_seq, uint32_t max_count = 32) {
        String json = "[";
        if (!mounted_ || !LittleFS.exists(path_)) {
            json += "]";
            return json;
        }
        File f = LittleFS.open(path_, "r");
        if (!f) {
            json += "]";
            return json;
        }

        const uint32_t count = static_cast<uint32_t>(f.size() / sizeof(MeasurementRecord96));
        uint32_t emitted = 0;
        MeasurementRecord96 rec{};
        for (uint32_t i = 0; i < count && emitted < max_count; ++i) {
            if (f.read(reinterpret_cast<uint8_t*>(&rec), sizeof(rec)) != sizeof(rec)) break;
            if (!verify(rec) || rec.seq <= after_seq) continue;
            if (emitted > 0) json += ",";
            char buf[320];
            snprintf(buf, sizeof(buf),
                     "{\"seq\":%llu,\"ts\":%llu,\"laeq\":%.2f,\"lceq\":%.2f,\"lzeq\":%.2f,"
                     "\"lafmax\":%.2f,\"lcpeak\":%.2f,\"moto\":%u,\"car\":%u,\"truck\":%u,\"heavy\":%u,"
                     "\"v_bus\":%.2f,\"p_mw\":%.1f,\"flags\":%u}",
                     static_cast<unsigned long long>(rec.seq),
                     static_cast<unsigned long long>(rec.epoch_s),
                     rec.laeq_db, rec.lceq_db, rec.lzeq_db, rec.laf_max_db, rec.lc_peak_db,
                     rec.cnt_motorcycle, rec.cnt_car, rec.cnt_truck, rec.cnt_heavy,
                     rec.bus_voltage_v, rec.power_mw, rec.flags);
            json += buf;
            ++emitted;
        }
        f.close();
        json += "]";
        return json;
    }

    // Export recent records as RFC 4180 CSV (downloadable via /api/history.csv or Serial 'csv')
    String exportRecentCsv(uint32_t max_count = 64) {
        String csv = "seq,epoch_s,laeq_db,lceq_db,lzeq_db,laf_max_db,lc_peak_db,"
                     "laeq_no_moto_db,laeq_no_heavy_db,cnt_motorcycle,cnt_car,cnt_truck,cnt_heavy,"
                     "bus_voltage_v,power_mw,flags\n";
        if (!mounted_ || !LittleFS.exists(path_)) return csv;
        File f = LittleFS.open(path_, "r");
        if (!f) return csv;

        const uint32_t count = static_cast<uint32_t>(f.size() / sizeof(MeasurementRecord96));
        const uint32_t start = (count > max_count) ? (count - max_count) : 0u;
        f.seek(static_cast<size_t>(start) * sizeof(MeasurementRecord96));

        MeasurementRecord96 rec{};
        for (uint32_t i = start; i < count; ++i) {
            if (f.read(reinterpret_cast<uint8_t*>(&rec), sizeof(rec)) != sizeof(rec)) break;
            if (!verify(rec)) continue;
            char line[220];
            snprintf(line, sizeof(line),
                     "%llu,%llu,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%u,%u,%u,%u,%.2f,%.1f,%u\n",
                     static_cast<unsigned long long>(rec.seq),
                     static_cast<unsigned long long>(rec.epoch_s),
                     rec.laeq_db, rec.lceq_db, rec.lzeq_db, rec.laf_max_db, rec.lc_peak_db,
                     rec.laeq_no_moto_db, rec.laeq_no_heavy_db,
                     rec.cnt_motorcycle, rec.cnt_car, rec.cnt_truck, rec.cnt_heavy,
                     rec.bus_voltage_v, rec.power_mw, rec.flags);
            csv += line;
        }
        f.close();
        return csv;
    }

    bool mounted() const { return mounted_; }
    uint32_t recordCount() const { return total_records_; }
    uint64_t lastSeq() const { return next_seq_ > 0 ? next_seq_ - 1u : 0u; }
    uint64_t lastSyncedSeq() const { return last_synced_seq_; }
    size_t totalBytes() const { return mounted_ ? LittleFS.totalBytes() : 0; }
    size_t usedBytes() const { return mounted_ ? LittleFS.usedBytes() : 0; }
    float retentionDaysCapacity() const {
        if (!mounted_) return 0.0f;
        const float max_recs = static_cast<float>(LittleFS.totalBytes()) / static_cast<float>(sizeof(MeasurementRecord96));
        return max_recs / 1440.0f; // days at 1-minute cadence
    }

private:
    const char* path_ = "/suara_v7_31d.bin";
    bool mounted_ = false;
    uint64_t next_seq_ = 1;
    uint64_t last_synced_seq_ = 0;
    uint32_t total_records_ = 0;
    Preferences prefs_;
};

} // namespace suara_store
