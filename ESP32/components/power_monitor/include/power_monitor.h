#pragma once

#include <cstdint>

namespace suara {
namespace power {

struct PowerReading {
    bool available = false;
    float bus_voltage_v = 0.0f;
    float shunt_voltage_mv = 0.0f;
    float current_ma = 0.0f;
    float power_mw = 0.0f;
    float battery_pct = -1.0f; // < 0 means unknown/not fitted
};

class PowerMonitor {
public:
    bool init(bool enabled, int sda_pin = -1, int scl_pin = -1, uint8_t i2c_addr = 0x40);
    bool sample(PowerReading& out);
    const PowerReading& lastReading() const { return last_; }
    bool isAvailable() const { return available_; }

    // Estimate 1S Li-Ion battery percentage from voltage (3.30V=0% .. 4.20V=100%)
    static float estimateLiIonSocPct(float voltage_v);

private:
    bool enabled_ = false;
    bool available_ = false;
    uint8_t addr_ = 0x40;
    PowerReading last_{};
};

} // namespace power
} // namespace suara
