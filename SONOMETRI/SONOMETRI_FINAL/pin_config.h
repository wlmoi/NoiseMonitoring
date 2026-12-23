#pragma once

#include <stddef.h>
#include <stdint.h>

// ============================================================================
// SUARA V7 — ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100) Pin Configuration
// ============================================================================
// Synchronized 1:1 with ESP32/components/board_config/include/board_config.h
// and ESP32/pinplanning.md. Compile-time static_assert prevents GPIO conflicts.
// ============================================================================

namespace suara_pins {

// --- Reserved System Pins (NEVER assign to peripherals) ---
static constexpr int kFlashPinMin = 26;
static constexpr int kFlashPinMax = 32; // 16 MiB QIO Flash
static constexpr int kPsramPinMin = 33;
static constexpr int kPsramPinMax = 37; // 8 MiB Octal PSRAM (N16R8)
static constexpr int kUsbDmPin    = 19;
static constexpr int kUsbDpPin    = 20;
static constexpr int kUart0TxPin  = 43;
static constexpr int kUart0RxPin  = 44;

// --- INMP441 I2S0 Digital Microphone (Conflict-Free) ---
static constexpr int kI2sSckPin   = 40; // BCLK / SCK (3.072 MHz @ 48 kHz)
static constexpr int kI2sWsPin    = 41; // LRCLK / WS (48 kHz)
static constexpr int kI2sSdPin    = 1;  // DOUT / SD (+ mandatory 100 kOhm pull-down to GND)

// --- OV5640 Onboard DVP Camera (ESP-0100 / Freenove ESP32-S3-CAM) ---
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

// --- Onboard MicroSD 1-Bit SDMMC (Disabled while GPIO40 = INMP441 SCK) ---
static constexpr int kSdClkPin    = 39;
static constexpr int kSdCmdPin    = 38;
static constexpr int kSdD0Pin     = -1; // Hardware slot uses GPIO40; keep card removed

// --- Optional Expansion Peripherals (Auto-detected / Isolated from Camera) ---
static constexpr int kAuxI2cSdaPin = 47; // OLED 1.3" (0x3C/0x3D), INA219 (0x40), DS3231 RTC (0x68), BME280 (0x76)
static constexpr int kAuxI2cSclPin = 21;
static constexpr int kGpsUartRxPin = 14; // GPS TX -> ESP32 RX (9600 baud)
static constexpr int kGpsUartTxPin = 2;  // ESP32 TX -> GPS RX
static constexpr int kStatusLedPin = 48; // Onboard WS2812 RGB LED (optional)

// --- Compile-Time Safety & Zero-Conflict Verification ---
constexpr bool isReservedFlashOrPsram(int pin) {
    return (pin >= kFlashPinMin && pin <= kFlashPinMax) ||
           (pin >= kPsramPinMin && pin <= kPsramPinMax);
}

constexpr bool isReservedUsbOrUart0(int pin) {
    return pin == kUsbDmPin || pin == kUsbDpPin ||
           pin == kUart0TxPin || pin == kUart0RxPin;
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
            !isReservedUsbOrUart0(pin) &&
            !isStrappingPin(pin));
}

struct PinEntry {
    const char* subsystem;
    const char* signal;
    int gpio;
    bool active_default;
};

static constexpr PinEntry kPinMap[] = {
    {"INMP441", "I2S_SCK",    kI2sSckPin,    true},
    {"INMP441", "I2S_WS",     kI2sWsPin,     true},
    {"INMP441", "I2S_SD",     kI2sSdPin,     true},
    {"OV5640",  "CAM_XCLK",   kCamXclkPin,   true},
    {"OV5640",  "CAM_PCLK",   kCamPclkPin,   true},
    {"OV5640",  "CAM_VSYNC",  kCamVsyncPin,  true},
    {"OV5640",  "CAM_HREF",   kCamHrefPin,   true},
    {"OV5640",  "CAM_SIOD",   kCamSdaPin,    true},
    {"OV5640",  "CAM_SIOC",   kCamSclPin,    true},
    {"OV5640",  "CAM_D0",     kCamD0Pin,     true},
    {"OV5640",  "CAM_D1",     kCamD1Pin,     true},
    {"OV5640",  "CAM_D2",     kCamD2Pin,     true},
    {"OV5640",  "CAM_D3",     kCamD3Pin,     true},
    {"OV5640",  "CAM_D4",     kCamD4Pin,     true},
    {"OV5640",  "CAM_D5",     kCamD5Pin,     true},
    {"OV5640",  "CAM_D6",     kCamD6Pin,     true},
    {"OV5640",  "CAM_D7",     kCamD7Pin,     true},
    {"MicroSD", "SDMMC_CLK",  kSdClkPin,     false},
    {"MicroSD", "SDMMC_CMD",  kSdCmdPin,     false},
    {"MicroSD", "SDMMC_D0",   kSdD0Pin,      false},
    {"AuxI2C",  "I2C_SDA",    kAuxI2cSdaPin, false},
    {"AuxI2C",  "I2C_SCL",    kAuxI2cSclPin, false},
    {"GPS",     "UART_RX",    kGpsUartRxPin, false},
    {"GPS",     "UART_TX",    kGpsUartTxPin, false},
    {"Status",  "RGB_LED",    kStatusLedPin, false},
};

static constexpr size_t kPinMapCount = sizeof(kPinMap) / sizeof(kPinMap[0]);

constexpr bool verifyNoConflicts() {
    for (size_t i = 0; i < kPinMapCount; ++i) {
        const int p = kPinMap[i].gpio;
        if (!isSafePeripheralPin(p)) return false;
        if (p < 0) continue;
        for (size_t j = i + 1; j < kPinMapCount; ++j) {
            if (kPinMap[j].gpio == p) return false;
        }
    }
    return true;
}

static_assert(verifyNoConflicts(),
              "SUARA_ESP32S3_V7 pin_config.h: GPIO conflict or unsafe reserved/strapping pin!");

} // namespace suara_pins
