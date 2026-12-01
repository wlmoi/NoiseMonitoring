#pragma once

#include <cstdint>
#include <string>

namespace suara {
namespace gps {

struct GpsFix {
    bool valid = false;
    bool fresh = false;
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double altitude_m = 0.0;
    double hdop = 99.9;
    double speed_knots = 0.0;
    uint8_t fix_quality = 0; // 0=invalid, 1=GPS, 2=DGPS
    uint8_t satellites = 0;
    uint32_t utc_hhmmss = 0;
    uint32_t utc_ddmmyy = 0;
    int64_t last_fix_ms = 0;
    uint64_t sentences_ok = 0;
    uint64_t sentences_bad_crc = 0;
};

class GpsDriver {
public:
    explicit GpsDriver(int64_t stale_timeout_ms = 5000);

    bool init(bool enabled, int rx_pin = -1, int tx_pin = -1, uint32_t baud = 9600);
    void poll(int64_t now_ms);

    // Portable NMEA-0183 GGA / RMC parser (verifies *XX XOR checksum)
    bool feedSentence(const std::string& sentence, int64_t now_ms);

    // Feed raw UART byte stream (splits on \r / \n)
    void feedBytes(const uint8_t* data, size_t len, int64_t now_ms);

    // Verify NMEA checksum (*HH)
    static bool verifyNmeaChecksum(const std::string& sentence);

    // Returns current fix with freshness evaluated against now_ms (NEVER fabricates coordinates)
    GpsFix getFix(int64_t now_ms) const;
    bool isEnabled() const { return enabled_; }

private:
    bool parseGga(const std::string& body, int64_t now_ms);
    bool parseRmc(const std::string& body, int64_t now_ms);
    static bool parseNmeaCoord(const std::string& field, char hemi, double& out_deg);

    int64_t stale_timeout_ms_;
    bool enabled_ = false;
    bool uart_ready_ = false;
    int uart_port_ = 1;
    std::string line_buf_;
    GpsFix fix_{};
};

} // namespace gps
} // namespace suara
