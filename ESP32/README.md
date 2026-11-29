# SUARA — Standalone ESP32-S3 Precision Acoustic & Multimodal Monitoring Instrument

**SUARA** (Smart Urban Acoustic & Roadside Analyzer) migrates the legacy Raspberry Pi + ESP32 split noise monitor (`New_Software`) into a single standalone **ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100)** firmware platform with real-time IEC 61672 Class 1 *design-target* digital acoustics, 31-band 1/3-octave analysis, 4096-point FFT, WAV recording, on-device automatic calibration, OV5640 traffic vision, edge acoustic classification, legacy + schema-v2 MQTT telemetry, and a fully offline embedded Web UI and engineering terminal.

> **Metrological Notice:** This firmware implements an **IEC 61672 Class 1 Design Target** digital signal processing chain. Software alone cannot certify Class 1 compliance; the physical INMP441 MEMS microphone (~61 dBA SNR, ~33 dBA EIN, 60 Hz–15 kHz −3 dB bandwidth) imposes hardware limits, and conformity requires accredited acoustic pattern evaluation and periodic verification (IEC 61672-2/-3, IEC 60942).

## Hardware Target (SKU ESP-0100 Provisional Pin Map)

- **MCU**: ESP32-S3-WROOM-1-N16R8 (Dual-Core 240 MHz, 512 KiB SRAM, 16 MiB QIO Flash, 8 MiB Octal PSRAM)
- **INMP441 I2S0**: `SCK=GPIO41`, `WS=GPIO1`, `SD=GPIO42`, `L/R=GND` (100 kΩ pull-down on SD recommended)
- **OV5640 Camera (Onboard)**: `XCLK=15`, `PCLK=13`, `VSYNC=6`, `HREF=7`, `SDA=4`, `SCL=5`, `D0..D7=11,9,8,10,12,18,17,16`
- **MicroSD 1-bit SDMMC (Provisional)**: `CLK=39`, `CMD=38`, `D0=40`
- **Reserved**: Flash (`26–32`), Octal PSRAM (`33–37`), USB Serial/JTAG (`19–20`), UART0 (`43–44`), Strapping (`0, 3, 45, 46`)
- **Optional Peripherals (Disabled by default until verified)**: Aux I2C (`SDA=2, SCL=47`), GPS UART (`RX=14, TX=21`), Status LED (`48`)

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

- Architecture & Acoustic Design: `docs/ARCHITECTURE.md`, `docs/ACOUSTIC_DESIGN_REVIEW.md`, `docs/DSP_THEORY.md`
- Hardware & Pin Planning: `docs/PIN_PLANNING.md`, `docs/WIRING_DIAGRAM.svg`, `docs/GPIO_CONFLICT_MATRIX.csv`
- Operation & Interfaces: `docs/USER_MANUAL.md`, `docs/TERMINAL_COMMANDS.md`, `docs/API_REFERENCE.md`
- Verification & Status Reports: `reports/IMPLEMENTATION_STATUS.md`, `reports/FINAL_ACCEPTANCE_REPORT.md`
