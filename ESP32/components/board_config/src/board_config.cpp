#include "board_config.h"

#include <cstdio>
#include <sstream>

namespace suara {
namespace board {

PinValidationResult validateBoardPinMap() {
    PinValidationResult res;
    for (size_t i = 0; i < kPinTableCount; ++i) {
        const int pin = kPinTable[i].gpio;
        if (kPinTable[i].provisional) {
            res.provisional_count++;
        }
        if (!isSafePeripheralPin(pin)) {
            res.reserved_violations++;
            res.ok = false;
        }
        if (pin < 0) continue;
        for (size_t j = i + 1; j < kPinTableCount; ++j) {
            if (kPinTable[j].gpio == pin) {
                res.conflict_count++;
                res.ok = false;
            }
        }
    }
    return res;
}

std::string formatPinTableText() {
    std::ostringstream oss;
    oss << "Board Profile: " << kBoardProfileName << "\n";
    oss << "Reserved: Flash=GPIO26-32, Octal-PSRAM=GPIO33-37, USB=GPIO19-20, UART0=GPIO43-44, Strapping=0,3,45,46\n";
    oss << "Subsystem   Signal       GPIO  Status       Default\n";
    oss << "--------------------------------------------------------\n";
    char line[128];
    for (size_t i = 0; i < kPinTableCount; ++i) {
        const auto& p = kPinTable[i];
        std::snprintf(line, sizeof(line), "%-11s %-12s %4d  %-12s %s\n",
                      p.subsystem, p.signal, p.gpio,
                      p.provisional ? "PROVISIONAL" : "CLEAN",
                      p.enabled_by_default ? "ON" : "OFF");
        oss << line;
    }
    const auto v = validateBoardPinMap();
    oss << "Validation: " << (v.ok ? "PASS" : "FAIL")
        << " (conflicts=" << v.conflict_count
        << ", reserved_violations=" << v.reserved_violations
        << ", provisional=" << v.provisional_count << ")\n";
    return oss.str();
}

std::string formatPinTableJson() {
    const auto v = validateBoardPinMap();
    std::ostringstream oss;
    oss << "{\"profile\":\"" << kBoardProfileName << "\","
        << "\"valid\":" << (v.ok ? "true" : "false") << ","
        << "\"conflicts\":" << v.conflict_count << ","
        << "\"provisional_count\":" << v.provisional_count << ","
        << "\"pins\":[";
    for (size_t i = 0; i < kPinTableCount; ++i) {
        const auto& p = kPinTable[i];
        if (i > 0) oss << ",";
        oss << "{\"subsystem\":\"" << p.subsystem << "\","
            << "\"signal\":\"" << p.signal << "\","
            << "\"gpio\":" << p.gpio << ","
            << "\"provisional\":" << (p.provisional ? "true" : "false") << ","
            << "\"default_enabled\":" << (p.enabled_by_default ? "true" : "false") << "}";
    }
    oss << "]}";
    return oss.str();
}

} // namespace board
} // namespace suara
