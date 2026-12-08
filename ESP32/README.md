# SUARA — Standalone ESP32-S3 Precision Acoustic & Multimodal Monitoring Instrument

**SUARA** (Smart Urban Acoustic & Roadside Analyzer) migrates the legacy Raspberry Pi + ESP32 split noise monitor (`New_Software`) into a single standalone **ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100)** firmware platform with real-time IEC 61672 Class 1 *design-target* digital acoustics, 31-band 1/3-octave analysis, 4096-point FFT, WAV recording, on-device automatic calibration, OV5640 traffic vision, edge acoustic classification, legacy + schema-v2 MQTT telemetry, and a fully offline embedded Web UI and engineering terminal.

> **Metrological Notice:** This firmware implements an **IEC 61672 Class 1 Design Target** digital signal processing chain. Software alone cannot certify Class 1 compliance; the physical INMP441 MEMS microphone (~61 dBA SNR, ~33 dBA EIN, 60 Hz–15 kHz −3 dB bandwidth) imposes hardware limits, and conformity requires accredited acoustic pattern evaluation and periodic verification (IEC 61672-2/-3, IEC 60942).

## Hardware Target (SKU ESP-0100 Provisional Pin Map)

- **MCU**: ESP32-S3-WROOM-1-N16R8 (Dual-Core 240 MHz, 512 KiB SRAM, 16 MiB QIO Flash, 8 MiB Octal PSRAM)
- **INMP441 I2S0**: `SCK=GPIO40`, `WS=GPIO41`, `SD=GPIO1`, `L/R=GND` for left or `3.3 V` for right (100 kΩ pull-down on SD recommended)
- **OV5640 Camera (Onboard)**: `XCLK=15`, `PCLK=13`, `VSYNC=6`, `HREF=7`, `SDA=4`, `SCL=5`, `D0..D7=11,9,8,10,12,18,17,16`
- **MicroSD 1-bit SDMMC**: disabled in SUARA. The reference slot uses `CLK=39`, `CMD=38`, `D0=40`. GPIO40 is assigned to microphone SCK.
- **Reserved**: Flash (`26–32`), Octal PSRAM (`33–37`), USB Serial/JTAG (`19–20`), UART0 (`43–44`), Strapping (`0, 3, 45, 46`)
- **Optional peripherals**: Aux I2C (`SDA=47, SCL=21`), GPS UART1 (`RX=14, TX=2`, 9600 baud), Status LED (`48`)
- Camera wiring and bench checks: [Pin planning](docs/PIN_PLANNING.md#2-onboard-camera-ov5640--microsd-assignments-esp-0100-provisional)

## Quick Start (Windows PowerShell)

```powershell
# 1. Locate ESP-IDF v5.2/v5.3, pack embedded web UI, and set target esp32s3
.\setup.ps1

# 2. Build firmware (add -SizeReport to print RAM/Flash breakdown)
.\build.ps1 -SizeReport

# 3. Flash and open serial monitor
.\flash.ps1 -Port COM5 -Monitor

# 4. Run native C++17 host tests, DSP verification, and web checks
.\test.ps1
```

## Documentation & Reports

- Pin Planning & Wiring (ESP32-S3 N16R8 CAM): `pinplanning.md`, `docs/PIN_PLANNING.md`, `docs/WIRING_DIAGRAM.svg`, `docs/GPIO_CONFLICT_MATRIX.csv`
- Arduino IDE Ready Sketch: `arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino`, `arduino/README_ARDUINO_IDE.md`, `arduino/compile_arduino.ps1`
- Local WhatsApp alerts for Arduino V7 and ESP-IDF: [OpenWA and SQLite setup](web/README.md#peringatan-whatsapp-lokal-dengan-openwa)
- Architecture & Acoustic Design: `docs/ARCHITECTURE.md`, `docs/ACOUSTIC_DESIGN_REVIEW.md`, `docs/DSP_THEORY.md`
- Operation & Interfaces: `docs/USER_MANUAL.md`, `docs/TERMINAL_COMMANDS.md`, `docs/API_REFERENCE.md`
- Verification & Status Reports: `reports/IMPLEMENTATION_STATUS.md`, `reports/FINAL_ACCEPTANCE_REPORT.md`
