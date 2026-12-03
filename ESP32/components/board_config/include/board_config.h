#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace suara {
namespace board {

// ============================================================================
// SUARA ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100) Provisional Hardware Profile
// ============================================================================
// NOTE: All pins are provisional until verified on the physical board with
// continuity probing. Optional peripherals default to disabled so unpopulated
// buses never disturb audio acquisition or boot strapping.

static constexpr const char* kBoardProfileName = "ESP32-S3-WROOM-N16R8-CAM-ESP0100-PROVISIONAL";
static constexpr const char* kFirmwareVersion  = "2.0.0";
static constexpr uint32_t kFlashSizeBytes      = 16u * 1024u * 1024u;
static constexpr uint32_t kPsramSizeBytes      = 8u * 1024u * 1024u;
static constexpr uint32_t kInternalSramBytes   = 512u * 1024u;
static constexpr uint32_t kCpuFreqMHz          = 240u;

// --- Reserved System Pins (NEVER assign to user peripherals) ---
static constexpr int kFlashPinMin = 26;
static constexpr int kFlashPinMax = 32;
static constexpr int kPsramPinMin = 33; // Octal PSRAM (N16R8)
static constexpr int kPsramPinMax = 37;
static constexpr int kUsbDmPin    = 19;
static constexpr int kUsbDpPin    = 20;
static constexpr int kUart0TxPin  = 43;
static constexpr int kUart0RxPin  = 44;

// --- Strapping Pins (avoid active pull-up/down that alters boot mode) ---
static constexpr int kStrappingPins[4] = {0, 3, 45, 46};

// --- INMP441 I2S0 Microphone (RandomNerdTutorials / user-requested right-side layout) ---
static constexpr int kI2sSckPin   = 40; // BCLK / SCK
static constexpr int kI2sWsPin    = 41; // LRCLK / WS
static constexpr int kI2sSdPin    = 1; // DOUT / SD (internal pull-down enabled)
// L/R tied to GND -> Left channel active (auto L/R stereo detection active)

// --- OV5640 Onboard Camera (ESP-0100 Freenove/ESP32-S3-CAM layout) ---
static constexpr int kCamPwdnPin  = -1;
static constexpr int kCamResetPin = -1;
static constexpr int kCamXclkPin  = 15;
static constexpr int kCamSdaPin   = 4;  // SIOD
static constexpr int kCamSclPin   = 5;  // SIOC
static constexpr int kCamD7Pin    = 16; // Y9
static constexpr int kCamD6Pin    = 17; // Y8
static constexpr int kCamD5Pin    = 18; // Y7
static constexpr int kCamD4Pin    = 12; // Y6
static constexpr int kCamD3Pin    = 10; // Y5
static constexpr int kCamD2Pin    = 8;  // Y4
static constexpr int kCamD1Pin    = 9;  // Y3
static constexpr int kCamD0Pin    = 11; // Y2
static constexpr int kCamVsyncPin = 6;
static constexpr int kCamHrefPin  = 7;
static constexpr int kCamPclkPin  = 13;

// --- Onboard MicroSD 1-bit SDMMC (Disabled while GPIO40 used for INMP441 SCLK) ---
static constexpr int kSdClkPin    = 39;
static constexpr int kSdCmdPin    = 38;
static constexpr int kSdD0Pin     = -1;

// --- Optional Peripherals (disabled by default until verified) ---
static constexpr int kAuxI2cSdaPin = 47;  // INA219 / BME280 (separate from camera SCCB)
static constexpr int kAuxI2cSclPin = 21;
static constexpr int kGpsUartRxPin = 14;  // GPS module TX -> ESP RX
static constexpr int kGpsUartTxPin = 2;   // ESP TX -> GPS module RX
static constexpr int kStatusLedPin = 48;  // Onboard addressable/status LED (provisional)
static constexpr int kUserBtnPin   = -1;  // Optional; GPIO0 is BOOT strapping pin

// ============================================================================
// Compile-Time GPIO Conflict & Safety Verification
// ============================================================================

constexpr bool isReservedFlashOrPsram(int pin) {
    return (pin >= kFlashPinMin && pin <= kFlashPinMax) ||
           (pin >= kPsramPinMin && pin <= kPsramPinMax);
}

constexpr bool isReservedUsb(int pin) {
    return pin == kUsbDmPin || pin == kUsbDpPin;
}

constexpr bool isReservedUart0(int pin) {
    return pin == kUart0TxPin || pin == kUart0RxPin;
}

constexpr bool isStrappingPin(int pin) {
    return pin == 0 || pin == 3 || pin == 45 || pin == 46;
}

constexpr bool isValidS3Gpio(int pin) {
    return (pin >= 0 && pin <= 21) || (pin >= 38 && pin <= 48);
}

constexpr bool isSafePeripheralPin(int pin) {
    return pin == -1 ||
           (isValidS3Gpio(pin) &&
            !isReservedFlashOrPsram(pin) &&
            !isReservedUsb(pin) &&
            !isReservedUart0(pin) &&
            !isStrappingPin(pin));
}

struct PinAssignment {
    const char* subsystem;
    const char* signal;
    int gpio;
    bool provisional;
    bool enabled_by_default;
};

static constexpr PinAssignment kPinTable[] = {
    {"INMP441",  "I2S_SCK",     kI2sSckPin,    false, true},
    {"INMP441",  "I2S_WS",      kI2sWsPin,     false, true},
    {"INMP441",  "I2S_SD",      kI2sSdPin,     false, true},
    {"OV5640",   "CAM_XCLK",    kCamXclkPin,   true,  true},
    {"OV5640",   "CAM_PCLK",    kCamPclkPin,   true,  true},
    {"OV5640",   "CAM_VSYNC",   kCamVsyncPin,  true,  true},
    {"OV5640",   "CAM_HREF",    kCamHrefPin,   true,  true},
    {"OV5640",   "CAM_SIOD",    kCamSdaPin,    true,  true},
    {"OV5640",   "CAM_SIOC",    kCamSclPin,    true,  true},
    {"OV5640",   "CAM_D0",      kCamD0Pin,     true,  true},
    {"OV5640",   "CAM_D1",      kCamD1Pin,     true,  true},
    {"OV5640",   "CAM_D2",      kCamD2Pin,     true,  true},
    {"OV5640",   "CAM_D3",      kCamD3Pin,     true,  true},
    {"OV5640",   "CAM_D4",      kCamD4Pin,     true,  true},
    {"OV5640",   "CAM_D5",      kCamD5Pin,     true,  true},
    {"OV5640",   "CAM_D6",      kCamD6Pin,     true,  true},
    {"OV5640",   "CAM_D7",      kCamD7Pin,     true,  true},
    {"MicroSD",  "SDMMC_CLK",   kSdClkPin,     true,  false},
    {"MicroSD",  "SDMMC_CMD",   kSdCmdPin,     true,  false},
    {"MicroSD",  "SDMMC_D0",    kSdD0Pin,      true,  false},
    {"AuxI2C",   "I2C_SDA",     kAuxI2cSdaPin, true,  false},
    {"AuxI2C",   "I2C_SCL",     kAuxI2cSclPin, true,  false},
    {"GPS",      "UART_RX",     kGpsUartRxPin, true,  false},
    {"GPS",      "UART_TX",     kGpsUartTxPin, true,  false},
    {"Status",   "RGB_LED",     kStatusLedPin, true,  false},
};

static constexpr size_t kPinTableCount = sizeof(kPinTable) / sizeof(kPinTable[0]);

constexpr bool verifyNoPinConflicts() {
    for (size_t i = 0; i < kPinTableCount; ++i) {
        int pin_i = kPinTable[i].gpio;
        if (!isSafePeripheralPin(pin_i)) {
            return false;
        }
        if (pin_i < 0) continue;
        for (size_t j = i + 1; j < kPinTableCount; ++j) {
            if (kPinTable[j].gpio == pin_i) {
                return false;
            }
        }
    }
    return true;
}

static_assert(verifyNoPinConflicts(),
              "SUARA board_config GPIO conflict or unsafe reserved/strapping pin assignment!");
static_assert(kI2sSckPin != kCamXclkPin && kI2sWsPin != kCamD1Pin,
              "INMP441 I2S pins must never collide with OV5640 camera pins!");
static_assert(!isReservedFlashOrPsram(kI2sSckPin) &&
              !isReservedFlashOrPsram(kI2sWsPin) &&
              !isReservedFlashOrPsram(kI2sSdPin),
              "INMP441 pins must not overlap Flash/Octal PSRAM GPIOs 26-37!");

// Runtime feature enablement flags (optional peripherals off by default)
struct BoardRuntimeConfig {
    bool camera_enabled = true;
    bool sdcard_enabled = false;
    bool gps_enabled = false;
    bool power_monitor_enabled = false;
    bool env_sensor_enabled = false;
    bool status_led_enabled = false;
    bool physical_pins_verified = false;
};

struct PinValidationResult {
    bool ok = true;
    uint32_t conflict_count = 0;
    uint32_t reserved_violations = 0;
    uint32_t provisional_count = 0;
};

PinValidationResult validateBoardPinMap();
std::string formatPinTableText();
std::string formatPinTableJson();

} // namespace board
} // namespace suara
