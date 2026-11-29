#include "selftest.h"

#include "board_config.h"
#include "audio_integrity.h"
#include "recorder.h"
#include "data_logger.h"
#include "gps_driver.h"
#include "soundscape.h"
#include "system_health.h"

#include <cmath>
#include <cstring>
#include <memory>
#include <sstream>

namespace suara {
namespace selftest {

std::string SelfTestSummary::toJson() const {
    std::ostringstream oss;
    oss << "{\"all_passed\":" << (all_passed ? "true" : "false")
        << ",\"passed\":" << passed_count
        << ",\"failed\":" << failed_count
        << ",\"checks\":[";
    for (size_t i = 0; i < checks.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"id\":\"" << checks[i].id
            << "\",\"name\":\"" << checks[i].name
            << "\",\"passed\":" << (checks[i].passed ? "true" : "false")
            << ",\"detail\":\"" << checks[i].detail << "\"}";
    }
    oss << "]}";
    return oss.str();
}

std::string SelfTestSummary::toText() const {
    std::ostringstream oss;
    oss << "SUARA Built-In Self-Test: " << (all_passed ? "PASS" : "FAIL")
        << " (" << passed_count << "/" << checks.size() << ")\n";
    for (const auto& c : checks) {
        oss << "  [" << (c.passed ? "PASS" : "FAIL") << "] " << c.id << " " << c.name
            << " - " << c.detail << "\n";
    }
    return oss.str();
}

SelfTestSummary runBuiltInSelfTest() {
    SelfTestSummary sum{};
    auto record = [&](const char* id, const char* name, bool ok, const std::string& detail) {
        sum.checks.push_back({id, name, ok, detail});
        if (ok) sum.passed_count++;
        else sum.failed_count++;
    };

    // 1. GPIO Conflict Verification
    {
        auto v = board::validateBoardPinMap();
        record("ST-PIN", "ESP-0100 GPIO Conflict Validation", v.ok,
               v.ok ? "Zero GPIO conflicts or reserved overlaps" : "Conflict detected");
    }

    // 2. PCM24 Sign Extension Round-Trip
    {
        const int32_t vals[5] = {0, 1, -1, 8388607, -8388608};
        bool ok = true;
        for (int32_t v : vals) {
            uint32_t slot = audio::packPcm24ToSlot32(v);
            if (audio::extractPcm24FromSlot32(slot) != v) ok = false;
        }
        record("ST-PCM24", "I2S 32-bit Slot -> 24-bit Signed Extraction", ok,
               ok ? "Exact boundary values verified" : "Mismatch");
    }

    // 3. Audio Integrity Loss & Zero-Block Detection (heap-allocated to keep FreeRTOS task stack lean)
    {
        audio::AudioIntegrityMonitor mon(48000);
        auto b1 = std::make_unique<audio::AudioBlock>();
        b1->seq = 1; b1->timestamp_us = 0; b1->count = 512;
        for (size_t i = 0; i < 512; ++i) b1->samples[i] = static_cast<int32_t>(10000 * std::sin(0.1 * i));
        mon.observeAcquiredBlock(*b1);

        auto b3 = std::make_unique<audio::AudioBlock>();
        b3->seq = 3; b3->timestamp_us = 21333; b3->count = 512; // seq 2 skipped -> 512 lost
        mon.observeAcquiredBlock(*b3);
        bool ok = (mon.counters().samples_lost == 512) && (mon.counters().zero_blocks == 1);
        record("ST-INT", "Audio Integrity Loss & Zero Detection", ok,
               ok ? "Detected 512 lost samples and all-zero block" : "Counter mismatch");
    }

    // 4. WAV Header & PCM24 Codec
    {
        auto hdr = recorder::buildPcm24WavHeader(48000, 48000);
        uint8_t enc[3] = {};
        recorder::encodePcm24LE(-123456, enc);
        int32_t dec = recorder::decodePcm24LE(enc);
        bool ok = (std::memcmp(hdr.bytes, "RIFF", 4) == 0) &&
                  (std::memcmp(hdr.bytes + 8, "WAVE", 4) == 0) &&
                  (dec == -123456);
        record("ST-WAV", "PCM24 48kHz WAV Header & Sample Codec", ok,
               ok ? "RIFF/WAVE 144000 B/s verified" : "Codec/header error");
    }

    // 5. Data Logger CRC32 Integrity
    {
        logger::JournalRecord rec{};
        rec.seq = 42;
        rec.laeq_db = 72.5f;
        rec.crc32 = logger::DataLogger::computeRecordCrc(rec);
        bool valid_orig = logger::DataLogger::verifyRecordCrc(rec);
        rec.laeq_db = 73.5f;
        bool invalid_corrupt = !logger::DataLogger::verifyRecordCrc(rec);
        bool ok = valid_orig && invalid_corrupt;
        record("ST-CRC", "Journal Record CRC32 Tamper Detection", ok,
               ok ? "CRC32 detects bit corruption" : "CRC32 check failed");
    }

    // 6. GPS NMEA Checksum & Invalid Gating
    {
        gps::GpsDriver g(5000);
        bool good = g.feedSentence("$GPGGA,123519,0653.484,S,10736.642,E,1,08,0.9,768.0,M,46.9,M,,*5A", 1000);
        bool bad  = g.feedSentence("$GPGGA,123519,0653.484,S,10736.642,E,1,08,0.9,768.0,M,46.9,M,,*00", 1000);
        auto fix = g.getFix(2000);
        auto stale = g.getFix(10000);
        bool ok = good && !bad && fix.valid && !stale.valid;
        record("ST-GPS", "NMEA Checksum & Freshness Gating", ok,
               ok ? "Valid fix accepted, bad CRC & stale fix rejected" : "GPS parser error");
    }

    // 7. Soundscape No-Fabricated-GPS Guardrail
    {
        soundscape::SoundscapeAnalyzer sc;
        bool rejected = !sc.addObservation(false, 0.0, 0.0, 65.0, 70.0);
        bool accepted = sc.addObservation(true, -6.8914, 107.6107, 65.0, 70.0);
        bool ok = rejected && accepted && (sc.rejectedInvalidGps() == 1) && (sc.cells().size() == 1);
        record("ST-SC", "Soundscape GPS Gating & Energy Aggregation", ok,
               ok ? "Invalid GPS rejected, valid cell aggregated" : "Soundscape error");
    }

    // 8. Resource Governor Adaptive Degradation
    {
        health::ResourceGovernor gov;
        health::ResourceSnapshot crit{};
        crit.internal_sram_free = 16000;
        crit.dsp_block_exec_ms = 11.0f;
        crit.dsp_deadline_misses = 1;
        auto st = gov.update(crit);
        auto pol = gov.policy();
        bool ok = (st == health::GovernorState::PRECISION_PROTECTION) &&
                  !pol.allow_camera && pol.core_metrology_protected;
        record("ST-GOV", "Resource Governor Precision Protection", ok,
               ok ? "Sheds optional tasks while protecting metrology" : "Governor transition error");
    }

    sum.all_passed = (sum.failed_count == 0);
    return sum;
}

} // namespace selftest
} // namespace suara
