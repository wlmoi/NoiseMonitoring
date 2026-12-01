# SUARA ESP32-S3 Implementation & Verification Status

> **Design Target Statement**: **IEC 61672 Class 1 Design Target** (NOT IEC Class 1 Certified). Physical acoustic calibration, hardware-in-the-loop bringup, and accredited conformity assessment remain pending physical target hardware.

## Evidence State Taxonomy
Every subsystem below distinguishes strictly among:
- **Implemented**: Source code & CMake build integration written in `ESP32/`.
- **Host-Compiled**: Compiled cleanly on Windows MSYS2 MinGW64 `g++ 14.2.0` (`-std=c++17 -O2 -Wall -Wextra`, 0 errors, 0 warnings, `-fno-exceptions` safe).
- **ESP-IDF Compiled**: **PASS** — Real `idf.py set-target esp32s3 && idf.py build` executed with ESP-IDF `v5.3.2` (`xtensa-esp32s3-elf-g++ 13.2.0`, 0 errors), producing `ESP32/artifacts/suara_esp32s3.bin` (1,592,144 B, 62.0% of 4 MiB `ota_0` free) and real `suara_esp32s3.map` (`used_diram = 143,391 / 341,760 B = 42.0%`, 193.7 KiB static internal SRAM free). See `BUILD_REPORT.md`, `BUILD_LOG.txt`, and `LINKER_MAP_ANALYSIS.md`.
- **Numerically Verified**: Verified by independent native C++17 host test suites against independent analytical IEC 61672-1 / IEC 61260-1 formulas and Python golden references.
- **Physically Calibrated / Standards Conformity Verified**: **NOT YET EXECUTED** (requires physical IEC 60942 Class 1 acoustic calibration, field dataset collection, and accredited lab pattern evaluation).

## Component Status Matrix (35 / 35 Components + `main/` + `selftest/` + `web/`)

| Domain | Components | Implemented | Host C++17 Compiled | Numerically Verified | ESP-IDF v5.3.2 Target Build | Physically Calibrated |
|---|---|---|---|---|---|---|
| Core Metrology & DSP (15) | `acoustic_math`, `weighting_filters`, `time_weighting`, `octave_analyzer`, `fft_analyzer`, `waveform`, `statistical_acoustics`, `exposure_analysis`, `noise_floor`, `event_detector`, `tonal_analysis`, `calibration`, `filter_optimizer`, `uncertainty`, `acoustic_engine` | YES | YES (0 warnings) | YES (12/12 C++ tests + Python golden ref) | **YES (0 errors)** | NO |
| Embedded Platform & Drivers (10) | `board_config`, `audio_driver`, `audio_integrity`, `recorder`, `data_logger`, `camera_driver`, `gps_driver`, `power_monitor`, `environmental_sensor`, `soundscape` | YES | YES (0 warnings) | YES (WAV, CRC32 power-loss recovery, NMEA, pins) | **YES (0 errors)** | NO |
| Connectivity, UI Backend & CLI (6) | `telemetry`, `mqtt_service`, `network_manager`, `web_server`, `terminal`, `system_health` | YES | YES (0 warnings) | YES (41-key legacy + v2 null, 37/37 CLI, Governor) | **YES (0 errors)** | NO |
| Edge AI, Vision & Fusion (4) | `audio_classifier`, `vision_classifier`, `object_tracker`, `sensor_fusion` | YES | YES (0 warnings) | YES (Synthetic prototype parity & fusion guardrails) | **YES (0 errors)** | NO |
| Unified App & Self-Test (2) | `main/` (`SuaraApp`), `selftest/` | YES | YES (0 warnings) | YES (Standalone offline + 8/8 POST self-tests) | **YES (0 errors)** | NO |
| Embedded Web UI | `ESP32/web/` -> `web_assets_embed.h` (18 gzipped assets, 56934 B) | YES | YES (`g++ -Werror`) | YES (6/6 pytest + Node JS logic tests, 0 CDNs) | **YES (0 errors)** | N/A |

## Verification Defect Closure Record
During independent verification, 2 real-hardware defects were caught in `fw-platform` and resolved prior to final sign-off:
1. **CRITICAL — ESP32-S3 Internal DRAM `.bss` Overflow**: `SuaraApp` originally embedded `AcousticEngine` (508096 B) by value inside `static SuaraApp app;`, pushing `.bss` to 547,480 B (> 512 KiB SRAM). Fixed by allocating `AcousticEngine` in Octal PSRAM (`MALLOC_CAP_SPIRAM`) via placement `new`, reducing `sizeof(SuaraApp)` to **20240 B (19.77 KiB)**.
2. **MODERATE — Mode C Calibration SOS Truncation**: `CalibrationNvsBlob::sos_coeffs` originally held 6 sections vs `kMaxCompSosSections = 8`. Expanded to 8 sections so full 4–8 SOS Mode C profiles persist intact.
