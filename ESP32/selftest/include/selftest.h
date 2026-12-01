#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace suara {
namespace selftest {

struct SelfTestCheck {
    std::string id;
    std::string name;
    bool passed = false;
    std::string detail;
};

struct SelfTestSummary {
    bool all_passed = false;
    uint32_t passed_count = 0;
    uint32_t failed_count = 0;
    std::vector<SelfTestCheck> checks;

    std::string toJson() const;
    std::string toText() const;
};

// Executes built-in hardware-independent + platform verification checks:
// GPIO conflict check, PCM24 sign-extension check, AudioIntegrity gap/clip check,
// WAV header & PCM24 round-trip, Journal CRC32 check, NMEA GPS checksum check,
// Soundscape GPS-gating check, ResourceGovernor hysteresis check.
SelfTestSummary runBuiltInSelfTest();

} // namespace selftest
} // namespace suara
