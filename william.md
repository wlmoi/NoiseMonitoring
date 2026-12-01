# SUARA ESP32-S3 Bring-Up & Engineering Log (`william.md`)

*2026-11-29. Standalone ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100) acoustic instrumentation migration, real-silicon bring-up, Wi-Fi/Web UI deployment, and INMP441 I2S hardware diagnosis.*

---

## 1. Current Status (2026-11-29, 20:45 WIB)

- **Standalone ESP32-S3 Firmware (`ESP32/`) — Built, Flashed & Live Verified on Silicon (`COM10`):**
  - Target hardware verified on real silicon: `ESP32-S3 (QFN56) rev v0.2`, **16 MiB QIO Flash @ 80 MHz**, **8 MiB Octal PSRAM (AP_3v3) @ 80 MHz (`SPI SRAM memory test OK`)**, **240 MHz**, MAC `28:84:85:8c:02:f0`.
  - Built with **ESP-IDF v5.3.2** (`xtensa-esp32s3-elf-g++ 13.2.0`) — **0 errors, 0 warnings** (`suara_esp32s3.bin` ≈ **1.59 MiB**, ~62% of 4 MiB `ota_0` free).
  - Runs 100% standalone on ESP32-S3 (no Raspberry Pi, no runtime Python/Streamlit, no browser-side acoustic math).
  - **20 / 21 Acceptance Gates PASS** (all software, DSP metrology, platform, Web UI, host C++17, and ESP-IDF target build gates passed; Gate G21 physical acoustic calibration & accredited Class 1 conformity remain pending working microphone & reference calibrator).
  - **Metrology classification:** **IEC 61672 Class 1 Design Target** (not IEC Class 1 certified).
- **Wi-Fi Mobile Hotspot & Embedded Web Dashboard — LIVE & WORKING:**
  - Auto-connects on boot to laptop 2.4 GHz Mobile Hotspot (`William A_DESKTOP-3S5LN80 1745`, RSSI `-13` to `-21 dBm`, DHCP IP `http://192.168.137.130/`) with SoftAP fallback (`SUARA-ESP32S3-AP` / `192.168.4.1`).
  - Embedded standalone Web UI packed into a **2-request single-bundle** (`/` with inline CSS + `/bundle.js`, **51.29 KiB gzipped**, zero CDN, zero client-side acoustic calculations).
  - Windows Desktop launcher created: `ESP32/SUARA_Control_Center.bat` + `ESP32/suara_hotspot_connect.ps1` + `ESP32/suara_open_dashboard.ps1`.
- **OV5640 Camera:** Not attached during initial audio bring-up; firmware handles gracefully as `CAMERA_UNAVAILABLE` (`Errors: 0`, zero crashes).
- **Hardware Blocker — INMP441 Microphone (`NO DATA` / Exact Zeros):**
  - Confirmed on real ESP32-S3 silicon via a **98-candidate I2S Auto-Probe** and live **GPIO electrical scan** (see Section 4 below). Matches the prior finding in `CLAUDE.md` and `Software/sekar.md` (2026-11-23): this INMP441 unit produces exact zeros (`0x00000000`).

---

## 2. What Was Migrated & Fixed (`New_Software.zip` → `ESP32/`)

Original `New_Software.zip` and `New_Software/` were kept unmodified; a read-only audit copy lives in `ESP32/legacy_reference/`.

| Subsystem | Legacy Issue (`New_Software` / `edge.cpp`) | SUARA ESP32-S3 Fix (`ESP32/`) | Verification |
|---|---|---|---|
| **Broadband LAeq / LZeq / LCeq** | Computed by summing 1/3-octave bands | Independent continuous broadband A/C/Z weighting + double-precision energy accumulators (fixed & rolling 1s..1h/session) | `test_dsp_metrology.exe` (12/12 PASS; analytical Leq err `≤ 0.0004 dB`, A/C/Z max err `0.0064 / 0.0022 / 0.0022 dB`) |
| **PCM24 Sensitivity** | Missing 3.0103 dB sine RMS vs peak offset | Exact `-26 dBFS @ 94 dB SPL` conversion verified (`0.000001 dB` error) | Host C++17 golden reference PASS |
| **31-Band 1/3-Octave** | Filter states reset every second (`-1.5 dB` low-band error) | Continuous shared-multirate decimation + 31 SOS Butterworth bands (20 Hz–20 kHz, 63 Hz–8 kHz marked validated) | Worst center error `0.0250 dB`, min 1-oct rejection `48.26 dB` |
| **FFT & Waveform** | Desktop-only / missing | 4096-pt Hann FFT (`CG=0.50`, `ENBW=1.50`, dBFS/SPL/PSD) + peak-preserving min/max waveform over binary WS `0x5355` | Host + live WS verified |
| **Silence / Invalid Data** | Published fake `14.9 dB` / `0 dB` on zeros | Emits `null` / `N/A` + 18-bit `QualityFlags` bitmask (never fabricates readings) | Host + live `/api/metrics` verified |
| **DSP Real-Time Speed** | Initial 64-bit `double` biquads took `54–93 ms` on Xtensa LX7 | Switched hot biquad/FFT paths to hardware FPU `float32` + ESP-DSP `dsps_biquad_f32_aes3` (accumulators kept `double`) | Regular block dropped to **`6.94 ms / 10.67 ms`** on real ESP32-S3 |
| **Calibration & Uncertainty** | External Python / fixed EQ | On-device Mode A/B/C auto-calibration, bounded 4–8 SOS EQ optimizer (`r < 0.995`, ±6 dB cap), CRC32 NVS persistence + rollback, GUM uncertainty | Mode B `0.0004 dB`, Mode C `1.49 → 0.46 dB` |
| **Edge AI & Vision** | Desktop Python / YOLO | Native Flash-resident C++ Random Forest audio (`23.3 KiB`) & hybrid 160×120 grayscale vision (`13.9 KiB`) + tracker + `TEMPORAL_CORRELATION_ONLY` fusion (`SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`) | Host C++17 + Python parity PASS |
| **Telemetry & Logging** | Raspberry Pi relay | Direct ESP-MQTT preserving all 41 legacy `kebisingan/alat1` keys + v2 schema + CRC32 power-loss journal + PCM24 48 kHz WAV recorder | Host power-loss & schema tests PASS |

---

## 3. Live Silicon Debugging Log (2026-11-29)

| Time | Observation / Issue | Root Cause | Fix Applied |
|---|---|---|---|
| 16:24 | `esptool` couldn't auto-reset `COM9` (`VID_303A&PID_4001`) | Plugged into USB-OTG running legacy TinyUSB CDC app | Switched to `COM10` / ROM Download Mode; flashed cleanly in 9.5 s |
| 16:50 | `selftest` overflowed `telemetry_task` stack & Core 1 WDT triggered | `AudioBlock` on stack + slow 64-bit `double` DSP (`54–93 ms`) | Heap-allocated test blocks, bumped stacks (`12–20 KiB`), optimized DSP to `float32` + ESP-DSP (`6.94 ms`) |
| 17:22 | `SUARA_Control_Center.bat` Option 3 PowerShell `ParserError` | Nested `.bat` → PowerShell → Python quote escaping | Extracted standalone `suara_hotspot_connect.ps1` & `suara_open_dashboard.ps1` (7/7 AST PASS) |
| 17:35 | Browser showed `DISCONNECTED` after flash | `WaveformSnapshot` (8.3 KiB) on `telemetry_task` stack + concurrent WS send | Moved to heap (`std::make_unique`) + serialized WS via `httpd_queue_work()` |
| 19:37 | 17 concurrent asset requests overwhelmed `httpd` (`max_open_sockets=10`) | 15 separate `.js` + CSS + HTML loaded simultaneously | Packed into 2-request bundle (`/` inline CSS + `/bundle.js`, `51.29 KiB` gz, `max_open_sockets=12`) |
| 20:30 | INMP441 still reading exact zeros (`left_peak_abs=0, right_peak_abs=0`) | Fixed GDMA (`dma_frame_num=256`), added `gpio_reset_pin()` to release JTAG (`GPIO 39–42`), ran 98-triplet auto-probe | **0/98 hits**; `GPIO_SCAN` confirmed onboard MicroSD pull-ups on `38/39/40` & dead/unpowered INMP441 |

---

## 4. Hardware Pin Plan & Live `GPIO_SCAN` Findings (ESP32-S3 N16R8 CAM / ESP-0100)

Live electrical scan executed directly on the physical board (`COM10`):
```text
GPIO_SCAN: EXT_HIGH=[4,5,38,39,40] EXT_LOW=[] TOGGLE=[] (others FLOAT)
```
- **`GPIO 4, 5`**: Onboard OV5640 SCCB pull-ups.
- **`GPIO 38, 39, 40`**: Onboard MicroSD 10 kΩ pull-ups (**avoid using `GPIO 40` for INMP441 `WS`!**).
- **`GPIO 26–32`**: Hard-reserved internal 16 MiB SPI Flash.
- **`GPIO 33–37`**: Hard-reserved internal 8 MiB Octal PSRAM (never use!).
- **`GPIO 19, 20`**: Native USB D− / D+.
- **`GPIO 43, 44`**: UART0 TX / RX.
- **`GPIO 0, 3, 45, 46`**: Boot / `VDD_SPI` strapping pins (never pull `GPIO 45` HIGH!).
- **Recommended Clean Floating Pins for INMP441:**
  - `VDD` → `3V3` (**3.3 V ONLY**, never 5 V!)
  - `GND` → `GND`
  - `L/R` → `GND` (Left slot; firmware also auto-detects Right slot)
  - `SCK` → `GPIO 41`
  - `WS` → `GPIO 1`
  - `SD` → `GPIO 42` (firmware enables internal pull-down; add 100 kΩ external pull-down if available)
  - *(Note: current `board_config.h` defaults to `42/40/41` with automatic boot probe; can be switched live without reflashing via terminal command `audio pins 41 1 42` or `audio probe`.)*

---

## 5. Next Hardware Checklist (To Unblock Real Acoustic Measurement)

1. **10-second ESP32 I2S sanity proof:** Unplug `SD` from the INMP441, touch the ESP32 `SD` pin (`GPIO 41` or configured `sd_pin`) to `3V3`, and run `audio raw` in the Web Terminal (`http://192.168.137.130/`). Seeing `0xFFFFFFFF` proves the ESP32-S3 I2S peripheral is 100% healthy.
2. **Verify 3.3 V directly across the INMP441 PCB pads** (`VDD`–`GND`) and confirm header pins are cleanly soldered.
3. **Replace the INMP441 breakout module** (previous board already flagged dead in `CLAUDE.md:18` & `Software/sekar.md`; brief 5 V or solder heat kills INMP441 into permanent `0x00000000` output).
4. **Rewire new INMP441 to clean floating pins (`SCK=41, WS=1, SD=42`)**, run `audio pins 41 1 42` (or `audio probe`), and verify `audio stats` shows `Mic: LIVE`, `0% zeros`, and realistic ambient `~35–55 dBA`.
5. **Physical Calibration (Gate G21):** Calibrate with a reference 1 kHz 94 dB SPL IEC 60942 calibrator or calibrated reference SLM using the embedded Calibration Wizard (Mode B + Mode C).

---

## 6. Quick Reference Commands

```powershell
# One-click Desktop / Project Control Center (Auto-COM, Wi-Fi Hotspot, Flash, Dashboard)
d:\NoiseMonitoring\NoiseMonitoring\ESP32\SUARA_Control_Center.bat

# Manual ESP-IDF v5.3.2 build & flash
cd d:\NoiseMonitoring\NoiseMonitoring\ESP32
.\build.ps1
.\flash.ps1 -Port COM10

# Web Terminal quick diagnostics (http://192.168.137.130/ -> >_ Terminal)
status
audio status
audio raw
audio probe
audio pins 41 1 42
audio test        # Injects 1 kHz 94 dB SPL internal DIGITAL_SELF_TEST
selftest
```
