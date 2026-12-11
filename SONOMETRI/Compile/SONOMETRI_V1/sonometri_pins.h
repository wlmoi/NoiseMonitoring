#pragma once

#include <stddef.h>
#include <stdint.h>

// ============================================================================
// SONOMETRI V1 — ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100) Pin Configuration
// ============================================================================
// Supports two mutually-verified compile-time profiles:
//   SONOMETRI_ENABLE_SDMMC == 0 : Baseline V7 wiring (INMP441 SCK=GPIO40, SD disabled)
//   SONOMETRI_ENABLE_SDMMC == 1 : PROVISIONAL SDMMC 1-bit wiring (ONLY SCK moved
//                                 to GPIO42; WS=41, DOUT=1, OV5640 untouched,
//                                 SD_CLK=39, SD_CMD=38, SD_D0=40).
// WARNING: Verify physical PCB continuity (power OFF) before enabling SDMMC=1.
// ============================================================================

#ifndef SONOMETRI_ENABLE_SDMMC
#define SONOMETRI_ENABLE_SDMMC 0
#endif

#ifndef SONOMETRI_ENABLE_CAMERA
#define SONOMETRI_ENABLE_CAMERA 0
#endif

#ifndef SONOMETRI_ENABLE_OLED
#define SONOMETRI_ENABLE_OLED 1
#endif

#ifndef SONOMETRI_ENABLE_GNSS
#define SONOMETRI_ENABLE_GNSS 0
#endif

namespace sonometri_pins {

// --- Hard-Reserved System Pins (NEVER assign to user peripherals) ---
static constexpr int kFlashPinMin = 26;
static constexpr int kFlashPinMax = 32; // 16 MiB QIO Flash
static constexpr int kPsramPinMin = 33;
static constexpr int kPsramPinMax = 37; // 8 MiB Octal PSRAM (N16R8)
static constexpr int kUsbDmPin    = 19; // Native USB D-
static constexpr int kUsbDpPin    = 20; // Native USB D+
static constexpr int kUart0TxPin  = 43; // Debug UART0 TX
static constexpr int kUart0RxPin  = 44; // Debug UART0 RX

// --- INMP441 I2S0 Digital Microphone ---
#if SONOMETRI_ENABLE_SDMMC
// PROVISIONAL: Move ONLY SCK to GPIO42 when onboard 1-bit SDMMC uses GPIO40=D0
static constexpr int  kI2sSckPin           = 42;
static constexpr bool kI2sSckIsProvisional = true;
#else
// Baseline V7 verified wiring (keep microSD slot empty!)
static constexpr int  kI2sSckPin           = 40;
static constexpr bool kI2sSckIsProvisional = false;
#endif
static constexpr int kI2sWsPin = 41; // LRCLK / WS (48.0 kHz)
static constexpr int kI2sSdPin = 1;  // DOUT / SD (+ mandatory 100 kOhm pull-down)

// --- Onboard MicroSD 1-Bit SDMMC (PROVISIONAL ESP-0100 layout) ---
#if SONOMETRI_ENABLE_SDMMC
static constexpr int kSdClkPin = 39;
static constexpr int kSdCmdPin = 38;
static constexpr int kSdD0Pin  = 40;
#else
static constexpr int kSdClkPin = -1;
static constexpr int kSdCmdPin = -1;
static constexpr int kSdD0Pin  = -1;
#endif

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

// --- Optional Expansion Peripherals (Isolated from Camera SCCB) ---
static constexpr int kAuxI2cSdaPin = 47; // OLED 1.3" (0x3C/0x3D), INA219 (0x40), RTC (0x68)
static constexpr int kAuxI2cSclPin = 21;
static constexpr int kGpsUartRxPin = 14; // GNSS TX -> ESP32 RX (9600 baud)
static constexpr int kGpsUartTxPin = 2;  // ESP32 TX -> GNSS RX
static constexpr int kStatusLedPin = 48; // Onboard RGB LED (provisional)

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
    bool provisional;
};

static constexpr PinEntry kPinMap[] = {
    {"INMP441", "I2S_SCK",   kI2sSckPin,    true,  kI2sSckIsProvisional},
    {"INMP441", "I2S_WS",    kI2sWsPin,     true,  false},
    {"INMP441", "I2S_SD",    kI2sSdPin,     true,  false},
    {"OV5640",  "CAM_XCLK",  kCamXclkPin,   SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_PCLK",  kCamPclkPin,   SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_VSYNC", kCamVsyncPin,  SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_HREF",  kCamHrefPin,   SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_SIOD",  kCamSdaPin,    SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_SIOC",  kCamSclPin,    SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_D0",    kCamD0Pin,     SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_D1",    kCamD1Pin,     SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_D2",    kCamD2Pin,     SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_D3",    kCamD3Pin,     SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_D4",    kCamD4Pin,     SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_D5",    kCamD5Pin,     SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_D6",    kCamD6Pin,     SONOMETRI_ENABLE_CAMERA != 0, true},
    {"OV5640",  "CAM_D7",    kCamD7Pin,     SONOMETRI_ENABLE_CAMERA != 0, true},
    {"MicroSD", "SDMMC_CLK", kSdClkPin,     SONOMETRI_ENABLE_SDMMC != 0,  true},
    {"MicroSD", "SDMMC_CMD", kSdCmdPin,     SONOMETRI_ENABLE_SDMMC != 0,  true},
    {"MicroSD", "SDMMC_D0",  kSdD0Pin,      SONOMETRI_ENABLE_SDMMC != 0,  true},
    {"AuxI2C",  "I2C_SDA",   kAuxI2cSdaPin, SONOMETRI_ENABLE_OLED != 0,   false},
    {"AuxI2C",  "I2C_SCL",   kAuxI2cSclPin, SONOMETRI_ENABLE_OLED != 0,   false},
    {"GNSS",    "UART_RX",   kGpsUartRxPin, SONOMETRI_ENABLE_GNSS != 0,   true},
    {"GNSS",    "UART_TX",   kGpsUartTxPin, SONOMETRI_ENABLE_GNSS != 0,   true},
    {"Status",  "RGB_LED",   kStatusLedPin, false, true},
};

static constexpr size_t kPinMapCount = sizeof(kPinMap) / sizeof(kPinMap[0]);

constexpr bool verifyNoPinConflicts() {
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

static_assert(verifyNoPinConflicts(),
              "SONOMETRI pin_config error: GPIO conflict or reserved/strapping pin violation!");
static_assert(SONOMETRI_ENABLE_SDMMC == 0 || (kI2sSckPin == 42 && kSdD0Pin == 40),
              "When SDMMC is enabled, INMP441 SCK must move to GPIO42 while SD_D0 uses GPIO40!");
static_assert(SONOMETRI_ENABLE_SDMMC == 1 || (kI2sSckPin == 40 && kSdD0Pin == -1),
              "When SDMMC is disabled, baseline V7 uses SCK=GPIO40 and SD_D0=-1!");

} // namespace sonometri_pins
