#include "power_monitor.h"
#include "board_config.h"

#ifdef ESP_PLATFORM
#include "driver/i2c.h"
#include "esp_log.h"
static const char* kTag = "power_monitor";
#endif

namespace suara {
namespace power {

bool PowerMonitor::init(bool enabled, int sda_pin, int scl_pin, uint8_t i2c_addr) {
    enabled_ = enabled;
    available_ = false;
    addr_ = i2c_addr;
    last_ = PowerReading{};
    if (!enabled_) return false;

    if (sda_pin < 0) sda_pin = board::kAuxI2cSdaPin;
    if (scl_pin < 0) scl_pin = board::kAuxI2cSclPin;

#ifdef ESP_PLATFORM
    i2c_config_t conf{};
    conf.mode = I2C_MODE_MASTER;
    conf.sda_io_num = static_cast<gpio_num_t>(sda_pin);
    conf.scl_io_num = static_cast<gpio_num_t>(scl_pin);
    conf.sda_pullup_en = GPIO_PULLUP_ENABLE;
    conf.scl_pullup_en = GPIO_PULLUP_ENABLE;
    conf.master.clk_speed = 100000;
    i2c_param_config(I2C_NUM_1, &conf);
    esp_err_t err = i2c_driver_install(I2C_NUM_1, conf.mode, 0, 0, 0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(kTag, "Aux I2C init failed: %s", esp_err_to_name(err));
        return false;
    }

    // Probe INA219 register 0x00 (Configuration)
    uint8_t reg = 0x00;
    uint8_t rx[2] = {};
    err = i2c_master_write_read_device(I2C_NUM_1, addr_, &reg, 1, rx, 2, pdMS_TO_TICKS(50));
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "INA219 not detected at 0x%02X -> UNAVAILABLE", addr_);
        return false;
    }
    available_ = true;
    return true;
#else
    (void)sda_pin;
    (void)scl_pin;
    return false;
#endif
}

bool PowerMonitor::sample(PowerReading& out) {
    if (!available_) {
        out = PowerReading{};
        out.available = false;
        return false;
    }
#ifdef ESP_PLATFORM
    uint8_t reg_bus = 0x02;
    uint8_t reg_shunt = 0x01;
    uint8_t bbuf[2] = {}, sbuf[2] = {};
    if (i2c_master_write_read_device(I2C_NUM_1, addr_, &reg_bus, 1, bbuf, 2, pdMS_TO_TICKS(50)) != ESP_OK ||
        i2c_master_write_read_device(I2C_NUM_1, addr_, &reg_shunt, 1, sbuf, 2, pdMS_TO_TICKS(50)) != ESP_OK) {
        out = PowerReading{};
        return false;
    }
    const uint16_t raw_bus = static_cast<uint16_t>((bbuf[0] << 8) | bbuf[1]);
    const int16_t raw_shunt = static_cast<int16_t>((sbuf[0] << 8) | sbuf[1]);
    out.available = true;
    out.bus_voltage_v = static_cast<float>((raw_bus >> 3) * 4) * 0.001f;
    out.shunt_voltage_mv = static_cast<float>(raw_shunt) * 0.01f;
    // Assume standard 0.1 ohm shunt resistor: I = Vshunt / 0.1 ohm
    out.current_ma = out.shunt_voltage_mv * 10.0f;
    out.power_mw = out.bus_voltage_v * out.current_ma;
    out.battery_pct = estimateLiIonSocPct(out.bus_voltage_v);
    last_ = out;
    return true;
#else
    out = PowerReading{};
    return false;
#endif
}

float PowerMonitor::estimateLiIonSocPct(float voltage_v) {
    if (voltage_v <= 3.30f) return 0.0f;
    if (voltage_v >= 4.20f) return 100.0f;
    return ((voltage_v - 3.30f) / (4.20f - 3.30f)) * 100.0f;
}

} // namespace power
} // namespace suara
