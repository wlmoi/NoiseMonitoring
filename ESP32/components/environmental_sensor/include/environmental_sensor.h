#pragma once

#include <cstdint>
#include <string>

namespace suara {
namespace env {

struct EnvironmentalReading {
    bool sensor_available = false;
    bool manually_verified = false;
    float temperature_c = 25.0f;
    float humidity_pct = 50.0f;
    float pressure_hpa = 1013.25f;
    float wind_speed_ms = 0.0f;
    bool windscreen_fitted = false;
    bool rain_present = false;
    float mic_height_m = 1.5f;
    float distance_to_reflector_m = 3.5f;
    std::string surface_type = "UNSPECIFIED";
    std::string weather_notes;

    // Protocol guardrail: ISO 1996 / SNI 8427 requires wind < 5 m/s, no rain, verified metadata
    bool meetsEnvironmentalProtocol() const {
        return (sensor_available || manually_verified) &&
               !rain_present &&
               (wind_speed_ms >= 0.0f && wind_speed_ms <= 5.0f);
    }
};

class EnvironmentalSensor {
public:
    bool init(bool enabled, int sda_pin = -1, int scl_pin = -1, uint8_t i2c_addr = 0x76);
    bool sample(EnvironmentalReading& out);

    // Manual protocol metadata entry (from Web UI / terminal)
    void setManualMetadata(const EnvironmentalReading& meta);
    const EnvironmentalReading& reading() const { return current_; }

private:
    bool enabled_ = false;
    bool available_ = false;
    uint8_t addr_ = 0x76;
    EnvironmentalReading current_{};
};

} // namespace env
} // namespace suara
