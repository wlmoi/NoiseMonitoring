#include "gps_driver.h"
#include "board_config.h"

#include <cmath>
#include <cstdlib>
#include <vector>

#ifdef ESP_PLATFORM
#include "driver/uart.h"
#include "esp_log.h"
static const char* kTag = "gps_driver";
#endif

namespace suara {
namespace gps {

namespace {
std::vector<std::string> splitCsv(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t pos = s.find(',', start);
        if (pos == std::string::npos) {
            out.push_back(s.substr(start));
            break;
        }
        out.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}
} // namespace

GpsDriver::GpsDriver(int64_t stale_timeout_ms)
    : stale_timeout_ms_(stale_timeout_ms > 500 ? stale_timeout_ms : 5000) {}

bool GpsDriver::init(bool enabled, int rx_pin, int tx_pin, uint32_t baud) {
    enabled_ = enabled;
    uart_ready_ = false;
    fix_ = GpsFix{};
    line_buf_.clear();
    if (!enabled_) return false;

    if (rx_pin < 0) rx_pin = board::kGpsUartRxPin;
    if (tx_pin < 0) tx_pin = board::kGpsUartTxPin;

#ifdef ESP_PLATFORM
    uart_config_t ucfg{};
    ucfg.baud_rate = static_cast<int>(baud);
    ucfg.data_bits = UART_DATA_8_BITS;
    ucfg.parity    = UART_PARITY_DISABLE;
    ucfg.stop_bits = UART_STOP_BITS_1;
    ucfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    ucfg.source_clk = UART_SCLK_DEFAULT;

    if (uart_driver_install(static_cast<uart_port_t>(uart_port_), 1024, 0, 0, nullptr, 0) != ESP_OK) {
        ESP_LOGW(kTag, "GPS UART driver install failed");
        return false;
    }
    if (uart_param_config(static_cast<uart_port_t>(uart_port_), &ucfg) != ESP_OK ||
        uart_set_pin(static_cast<uart_port_t>(uart_port_), tx_pin, rx_pin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
        ESP_LOGW(kTag, "GPS UART config failed");
        return false;
    }
    uart_ready_ = true;
    return true;
#else
    (void)rx_pin;
    (void)tx_pin;
    (void)baud;
    return true;
#endif
}

void GpsDriver::poll(int64_t now_ms) {
#ifdef ESP_PLATFORM
    if (!enabled_ || !uart_ready_) return;
    uint8_t buf[128];
    int n = uart_read_bytes(static_cast<uart_port_t>(uart_port_), buf, sizeof(buf), 0);
    if (n > 0) {
        feedBytes(buf, static_cast<size_t>(n), now_ms);
    }
#else
    (void)now_ms;
#endif
}

void GpsDriver::feedBytes(const uint8_t* data, size_t len, int64_t now_ms) {
    if (!data || len == 0) return;
    for (size_t i = 0; i < len; ++i) {
        char c = static_cast<char>(data[i]);
        if (c == '\r' || c == '\n') {
            if (!line_buf_.empty()) {
                feedSentence(line_buf_, now_ms);
                line_buf_.clear();
            }
        } else if (line_buf_.size() < 128) {
            line_buf_.push_back(c);
        }
    }
}

bool GpsDriver::verifyNmeaChecksum(const std::string& sentence) {
    if (sentence.size() < 6 || sentence[0] != '$') return false;
    size_t star = sentence.find('*');
    if (star == std::string::npos || star + 2 >= sentence.size()) return false;
    int hi = hexNibble(sentence[star + 1]);
    int lo = hexNibble(sentence[star + 2]);
    if (hi < 0 || lo < 0) return false;
    const uint8_t expected = static_cast<uint8_t>((hi << 4) | lo);
    uint8_t computed = 0;
    for (size_t i = 1; i < star; ++i) {
        computed ^= static_cast<uint8_t>(sentence[i]);
    }
    return computed == expected;
}

bool GpsDriver::parseNmeaCoord(const std::string& field, char hemi, double& out_deg) {
    if (field.empty()) return false;
    char* endp = nullptr;
    double raw = std::strtod(field.c_str(), &endp);
    if (!endp || endp == field.c_str() || !std::isfinite(raw)) return false;
    double deg = std::floor(raw / 100.0);
    double mins = raw - deg * 100.0;
    double dec = deg + mins / 60.0;
    if (hemi == 'S' || hemi == 'W') dec = -dec;
    else if (hemi != 'N' && hemi != 'E') return false;
    if ((hemi == 'N' || hemi == 'S') && std::fabs(dec) > 90.0) return false;
    if ((hemi == 'E' || hemi == 'W') && std::fabs(dec) > 180.0) return false;
    out_deg = dec;
    return true;
}

bool GpsDriver::feedSentence(const std::string& sentence, int64_t now_ms) {
    if (!verifyNmeaChecksum(sentence)) {
        fix_.sentences_bad_crc++;
        return false;
    }
    size_t star = sentence.find('*');
    std::string body = sentence.substr(1, star - 1);
    if (body.size() < 5) return false;
    std::string type = body.substr(2, 3); // Handles GP, GN, GL, GA prefixes

    if (type == "GGA") {
        if (parseGga(body, now_ms)) {
            fix_.sentences_ok++;
            return true;
        }
    } else if (type == "RMC") {
        if (parseRmc(body, now_ms)) {
            fix_.sentences_ok++;
            return true;
        }
    }
    return false;
}

bool GpsDriver::parseGga(const std::string& body, int64_t now_ms) {
    auto f = splitCsv(body);
    if (f.size() < 10) return false;
    int quality = std::atoi(f[6].c_str());
    fix_.fix_quality = static_cast<uint8_t>(quality > 0 ? quality : 0);
    fix_.satellites  = static_cast<uint8_t>(std::atoi(f[7].c_str()));
    if (!f[8].empty()) fix_.hdop = std::strtod(f[8].c_str(), nullptr);
    if (!f[9].empty()) fix_.altitude_m = std::strtod(f[9].c_str(), nullptr);
    if (!f[1].empty()) fix_.utc_hhmmss = static_cast<uint32_t>(std::strtod(f[1].c_str(), nullptr));

    if (quality <= 0 || f[2].empty() || f[3].empty() || f[4].empty() || f[5].empty()) {
        fix_.valid = false;
        return true;
    }

    double lat = 0.0, lon = 0.0;
    if (parseNmeaCoord(f[2], f[3][0], lat) && parseNmeaCoord(f[4], f[5][0], lon)) {
        fix_.latitude_deg = lat;
        fix_.longitude_deg = lon;
        fix_.valid = true;
        fix_.last_fix_ms = now_ms;
        return true;
    }
    fix_.valid = false;
    return false;
}

bool GpsDriver::parseRmc(const std::string& body, int64_t now_ms) {
    auto f = splitCsv(body);
    if (f.size() < 10) return false;
    if (!f[1].empty()) fix_.utc_hhmmss = static_cast<uint32_t>(std::strtod(f[1].c_str(), nullptr));
    if (!f[9].empty()) fix_.utc_ddmmyy = static_cast<uint32_t>(std::atoi(f[9].c_str()));
    if (!f[7].empty()) fix_.speed_knots = std::strtod(f[7].c_str(), nullptr);

    if (f[2] != "A" || f[3].empty() || f[4].empty() || f[5].empty() || f[6].empty()) {
        fix_.valid = false;
        return true;
    }

    double lat = 0.0, lon = 0.0;
    if (parseNmeaCoord(f[3], f[4][0], lat) && parseNmeaCoord(f[5], f[6][0], lon)) {
        fix_.latitude_deg = lat;
        fix_.longitude_deg = lon;
        fix_.valid = true;
        if (fix_.fix_quality == 0) fix_.fix_quality = 1;
        fix_.last_fix_ms = now_ms;
        return true;
    }
    fix_.valid = false;
    return false;
}

GpsFix GpsDriver::getFix(int64_t now_ms) const {
    GpsFix out = fix_;
    if (!out.valid) {
        out.fresh = false;
        return out;
    }
    const int64_t age = now_ms - out.last_fix_ms;
    out.fresh = (age >= 0 && age <= stale_timeout_ms_);
    if (!out.fresh) {
        out.valid = false;
    }
    return out;
}

} // namespace gps
} // namespace suara
