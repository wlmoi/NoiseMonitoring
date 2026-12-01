# Python-to-C++ Migration Guide (`New_Software.zip` → Standalone ESP32-S3 Firmware)

## 1. Migration Overview
This document maps every module, mathematical routine, protocol, and hardware interface in the legacy Raspberry Pi + ESP32-S3 system (`ESP32/legacy_reference/New_Software/`) onto the new standalone ESP-IDF C++17 firmware inside `ESP32/`.

## 2. Module-by-Module Mapping

| Legacy File (`New_Software/`) | Legacy Role & Runtime | New Standalone ESP32-S3 Component | Key Engineering Improvements |
| :--- | :--- | :--- | :--- |
| `edge.cpp` | Arduino ESP32-S3 @ 80 MHz, legacy `driver/i2s.h`, fixed `INMP441` EQ + `DC_BLOCKER`, USB CDC binary frames | `components/board_config/`, `components/audio_driver/`, `components/audio_integrity/`, `components/power_monitor/` | ESP-IDF v5 `driver/i2s_std.h` at 240 MHz dual-core; removed invalid `use_apll=true` on S3; internal DMA SRAM >= 160 ms; ESP-0100 conflict-free GPIO map (SCK=41, WS=1, SD=42); dead-mic/clip/drop counters. |
| `hardware/frames.py`, `utils/ring_buffer.py` | 24,032-byte USB CDC framing & Python ring buffer | Eliminated (zero USB bridge needed); internal DMA ring buffer in `audio_driver` | Removes USB serial bottleneck, frame corruption risk, and Raspberry Pi dependency entirely. |
| `main.py` (`OctaveFilterBank`, analyzer loop) | Stateless 1-second `resample_poly` + `sosfilt`, static A/C table addition, band-summed Leq | `components/acoustic_math/`, `components/weighting_filters/`, `components/time_weighting/`, `components/octave_analyzer/`, `components/acoustic_engine/` | Independent continuous A/C/Z SOS filters; continuous multirate 31-band filter bank (zero 1 s state reset); exact `FS_rms = 2^23 / sqrt(2)` fixing `-3.0103 dB` bug; fixed C-weighting high-frequency response (+8.2 dB bug eliminated); double-precision accumulators; Fast/Slow & `LCpeak`; `NaN`/`QualityFlags` instead of fake `0.0` / `14.9 dBZ`. |
| `octave_filter.py` | ANSI S1.11 / IEC 61260 base-10 frequency grid & downsampling factor | `components/octave_analyzer/` + `tools/coefficient_generation/design_filters.py` | Preserves exact base-10 $G = 10^{3/10}$ center frequencies ($20\text{ Hz}$–$20\text{ kHz}$); replaces per-band isolated `resample_poly` with shared stateful power-of-2 decimation pyramid. |
| `core/acoustics.py`, `penjumlahan_log.py` | Energy-domain Leq averaging & log-sum helper (clamped to `0.0` on low energy) | `components/acoustic_math/` | Exact IEEE-754 `double` energy integration with NaN/invalid propagation instead of silent `0.0 dB` clamping. |
| `core/calibration.py`, `tools/calibrate.py`, `examples/calibration_*.csv` | Offline Python median offset fitting & holdout CSV validation | `components/calibration/`, `components/filter_optimizer/`, `components/uncertainty/` | Full on-device Mode A/B/C calibration wizard, automatic 1 kHz tone lock, bounded 4–8 SOS parametric EQ optimizer ($\pm 6\text{ dB}$, $|p| < 0.995$), independent holdout gate, GUM uncertainty engine, NVS CRC32 persistence & rollback. |
| `config/telemetry.py`, `services/telemetry.py`, `services/publisher.py` | MQTT `kebisingan/alat1` (41 fields, hardcoded `localhost:1883`, QoS 1) | `components/telemetry/`, `components/mqtt_service/` | Preserves exact 41-field legacy topic `kebisingan/alat1` (including `freq_00031_5`) + adds versioned schema v2 (`suara/{device_id}/*`) with JSON `null` for invalid metrics, configurable broker/TLS/auth, LWT, and bounded offline queue. |
| `geolocation/gps.py` | Pi UART `/dev/ttyAMA0` `pynmea2` GGA reader | `components/gps_driver/` | Native zero-dependency C++ NMEA GGA/RMC parser with fix freshness age and coordinate bounds validation (optional pins RX=14, TX=21, disabled by default). |
| `services/soundscape.py`, `tools/soundscape.py`, `ui/soundscape.*` | Coarse 0.002° (~222 m) JSONL soundscape recorder & offline HTML export | `components/soundscape/` + embedded Web UI Soundscape tab | On-device coarse-cell duration-weighted energy aggregation gated on fresh GPS ($\le 15\text{ s}$), non-clipped, non-calibration intervals; zero exact coordinate persistence. |
| `ui/plotting.py` | Headless Matplotlib PNG plot saved to Pi disk | `web/` (embedded HTML5 Canvas/SVG SPA) + `components/web_server/` | Real-time interactive 31-band, 4096-pt FFT, and waveform oscilloscope served gzipped directly from ESP32-S3 Flash with PNG/CSV/WAV/HTML report export. |
| *(New in standalone ESP32-S3)* | Not present in `New_Software.zip` | `components/fft_analyzer/`, `components/waveform/`, `components/statistical_acoustics/`, `components/exposure_analysis/`, `components/event_detector/`, `components/tonal_analysis/`, `components/noise_floor/`, `components/recorder/`, `components/data_logger/`, `components/camera_driver/`, `components/audio_classifier/`, `components/vision_classifier/`, `components/object_tracker/`, `components/sensor_fusion/`, `components/terminal/`, `components/system_health/` | Full laboratory SLM feature set, lossless PCM24 WAV recording, native Edge AI & OV5640 traffic vision, real-time Resource Governor, POST, `DIGITAL_SELF_TEST`, and shared WS/Serial terminal CLI. |

## 3. Exact Legacy Compatibility Preserved
1. **MQTT Legacy Topic & Keys (`kebisingan/alat1`, QoS 1)**:
   - Exact 10 scalar keys: `no_dev`, `tanda`, `leq_total_weighted_a`, `leq_total_weighted_c`, `calib_mode`, `leq_total`, `lat`, `lon`, `gps_valid`, `batt`.
   - Exact 31 frequency keys (`config/telemetry.py`): `freq_00020`, `freq_00025`, `freq_00031_5` (note underscore `_5`), `freq_00040` ... `freq_20000`.
   - Finite-number guarantee: legacy `kebisingan/alat1` never publishes `NaN`/`Infinity`, and gates dead-mic/zero-energy intervals instead of emitting bogus `14.9 dBZ`.
2. **Legacy Calibration CSV Schema**:
   - Compatible with `hardware_gain,device_lzeq,reference_lzeq,device_laeq,reference_laeq` (+ optional `device_lceq,reference_lceq` and optional 31-band paired `device_<freq_key>,reference_<freq_key>`).
3. **Coarse Soundscape Cell Geometry**:
   - Retains `CELL_DEGREES = 0.002` ($\approx 222\text{ m}$ N/S) and `MAX_FIX_AGE_SEC = 15.0` privacy & freshness policy.

## 4. Breaking Hardware Changes (ESP32-S3-DevKitC-1-N8R2 → ESP-0100 CAM N16R8)
Because SKU ESP-0100 adds an onboard OV5640 camera and 1-bit MicroSD slot plus Octal PSRAM (GPIO33–37), **all legacy `edge.cpp` peripheral pins conflict** and MUST be rewired:
- **INMP441**: Legacy `SCK=39, WS=9, SD=15` conflicted with SD_CLK=39, OV5640 D1=9, OV5640 XCLK=15 → **New: `SCK=41, WS=1, SD=42` (+ 100 kΩ pull-down to GND), `L/R=GND`**.
- **Aux I2C (INA219/Env)**: Legacy `SDA=4, SCL=5` conflicted with OV5640 SCCB → **New optional Aux I2C: `SDA=2, SCL=47` (disabled by default)**.
- **GPS UART**: Legacy `RX=18, TX=17` conflicted with OV5640 D5/D6 → **New optional UART: `RX=14, TX=21` (disabled by default)**.
- **Buttons**: Legacy `BTN_UP=3` (strapping), `BTN_DOWN=10` (OV5640 D3) → **Primary control moved to Web UI & Terminal CLI; optional GPIO0 boot/user button only**.
