#include "environmental_sensor.h"
#include "board_config.h"

#ifdef ESP_PLATFORM
#include "driver/i2c.h"
#include "esp_log.h"
static const char* kTag = "env_sensor";
#endif

namespace suara {
namespace env {

bool EnvironmentalSensor::init(bool enabled, int sda_pin, int scl_pin, uint8_t i2c_addr) {
    enabled_ = enabled;
    available_ = false;
    addr_ = i2c_addr;
    current_.sensor_available = false;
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
        return false;
    }

    // Probe BME280/BMP280 chip ID register 0xD0
    uint8_t reg = 0xD0;
    uint8_t chip_id = 0;
    err = i2c_master_write_read_device(I2C_NUM_1, addr_, &reg, 1, &chip_id, 1, pdMS_TO_TICKS(50));
    if (err != ESP_OK || (chip_id != 0x60 && chip_id != 0x58)) {
        ESP_LOGW(kTag, "BME280/BMP280 not detected at 0x%02X -> UNAVAILABLE", addr_);
        return false;
    }
    available_ = true;
    current_.sensor_available = true;
    return true;
#else
    (void)sda_pin;
    (void)scl_pin;
    return false;
#endif
}

bool EnvironmentalSensor::sample(EnvironmentalReading& out) {
    out = current_;
    return available_;
}

void EnvironmentalSensor::setManualMetadata(const EnvironmentalReading& meta) {
    const bool hw_avail = available_;
    current_ = meta;
    current_.sensor_available = hw_avail;
    current_.manually_verified = true;
}

} // namespace env
} // namespace suara
