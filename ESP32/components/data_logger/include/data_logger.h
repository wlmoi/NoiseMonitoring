#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace suara {
namespace logger {

static constexpr uint32_t kJournalMagic         = 0x53554152u; // "SUAR"
static constexpr uint16_t kJournalSchemaVersion = 2u;
static constexpr size_t   kNumOctaveBands       = 31u;

// Standard IEEE 802.3 CRC32 (polynomial 0xEDB88320)
uint32_t computeCrc32(const uint8_t* data, size_t len);

// Fixed-size binary measurement journal record (power-loss-resilient append-only)
#pragma pack(push, 1)
struct JournalRecord {
    uint32_t magic = kJournalMagic;
    uint16_t schema_version = kJournalSchemaVersion;
    uint16_t reserved = 0;
    uint64_t seq = 0;
    uint64_t timestamp_ms = 0;
    uint32_t quality_flags = 0;
    uint32_t interval_s = 1;

    float laeq_db = 0.0f;
    float lzeq_db = 0.0f;
    float lceq_db = 0.0f;
    float laf_db  = 0.0f;
    float las_db  = 0.0f;
    float lcpeak_db = 0.0f;
    float l10_db  = 0.0f;
    float l50_db  = 0.0f;
    float l90_db  = 0.0f;
    float l95_db  = 0.0f;
    float uncertainty_db = 0.0f;

    float bands_z_db[kNumOctaveBands] = {};
    uint32_t valid_mask = 0; // bit0=laeq, bit1=lzeq, bit2=lceq, bit3=laf, bit4=lcpeak, bit5=bands

    double lat_deg = 0.0;
    double lon_deg = 0.0;
    uint8_t gps_valid = 0;
    uint8_t cal_mode = 0;
    uint8_t audio_class_id = 11; // UNKNOWN
    uint8_t vehicle_count_total = 0;

    char cal_profile_id[24] = {};
    uint32_t crc32 = 0; // CRC32 over all preceding bytes of JournalRecord
};
#pragma pack(pop)

struct JournalRecoveryReport {
    size_t valid_records = 0;
    size_t corrupted_or_truncated_records = 0;
    size_t truncated_tail_bytes = 0;
    uint64_t last_valid_seq = 0;
    bool recovered_cleanly = true;
};

// Calibration profile persistence blob stored in dedicated cal_nvs partition (NEVER high-rate logging)
struct CalibrationNvsBlob {
    uint32_t magic = 0x43414C32u; // "CAL2"
    uint16_t version = 1;
    uint16_t num_sos_sections = 0;
    char profile_id[24] = "UNVERIFIED_DEFAULT";
    double sensitivity_dbfs_at_94db = -26.0;
    double gain_linear = 1.0;
    double uncertainty_db = 3.0;
    uint64_t calibrated_timestamp_s = 0;
    uint32_t valid_until_timestamp_s = 0;
    uint8_t verified = 0;
    uint8_t active = 0;
    double sos_coeffs[8][6] = {}; // Up to 8 biquad sections (matches kMaxCompSosSections) [b0,b1,b2,a0,a1,a2]
    uint32_t crc32 = 0;
};

class DataLogger {
public:
    explicit DataLogger(size_t max_ram_history = 256);

    // Open or create append-only journal file; automatically detects & trims corrupted power-loss tail
    bool openJournal(const std::string& path, JournalRecoveryReport* report = nullptr);
    void closeJournal();

    // Append a measurement record (computes CRC32, fsyncs/flushes on file, caches in bounded RAM ring)
    bool append(JournalRecord rec);

    // Query cached recent records
    const std::vector<JournalRecord>& recentRecords() const { return recent_; }
    uint64_t totalAppended() const { return total_appended_; }
    uint64_t writeFailures() const { return write_failures_; }
    const JournalRecoveryReport& lastRecovery() const { return last_recovery_; }

    // Export records to CSV or JSON (using null/empty for NaN/invalid fields)
    std::string exportCsv() const;
    std::string exportJson() const;

    // Persist and restore calibration profile (uses ESP-IDF cal_nvs partition on ESP_PLATFORM,
    // or atomic temp+rename binary file on host tests)
    static bool saveCalibrationProfile(const CalibrationNvsBlob& blob,
                                       const std::string& host_fallback_path = "");
    static bool loadCalibrationProfile(CalibrationNvsBlob& out_blob,
                                       const std::string& host_fallback_path = "");

    static uint32_t computeRecordCrc(const JournalRecord& rec);
    static bool verifyRecordCrc(const JournalRecord& rec);
    static uint32_t computeCalBlobCrc(const CalibrationNvsBlob& blob);
    static bool verifyCalBlobCrc(const CalibrationNvsBlob& blob);

private:
    size_t max_ram_history_;
    std::string journal_path_;
    std::vector<JournalRecord> recent_;
    uint64_t next_seq_ = 1;
    uint64_t total_appended_ = 0;
    uint64_t write_failures_ = 0;
    JournalRecoveryReport last_recovery_{};
    bool journal_open_ = false;
};

} // namespace logger
} // namespace suara
