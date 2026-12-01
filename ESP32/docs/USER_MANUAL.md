# SUARA User Manual — Standalone ESP32-S3 Precision Acoustic Instrument

> **Instrument Identification**: SUARA on ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100) + INMP441 + OV5640  
> **Metrological Notice**: **IEC 61672 Class 1 Design Target — NOT IEC Class 1 Certified**. Mode A defaults to `FACTORY_ESTIMATE` until Mode B/C calibration is completed.

## 1. Quick Start
1. **Hardware Connection**: Wire the INMP441 microphone per [PIN_PLANNING.md](PIN_PLANNING.md) (`SCK=41, WS=1, SD=42 + 100kΩ→GND, L/R=GND, VDD=3.3V`). Never apply 5 V to the INMP441.
2. **Power On**: Connect a clean **$5.0\text{ V} \ge 2.0\text{ A}$** USB-C power supply to the ESP-0100.
3. **Connect to the Embedded Web UI (Zero Internet Required)**:
   - **STA Mode**: If configured for your Wi-Fi network, browse to `http://suara.local` or the DHCP IP printed on the USB Serial console.
   - **Standalone SoftAP Fallback**: If no Wi-Fi STA is available, join Wi-Fi SSID `SUARA-XXXX` (default local AP) and browse to `http://192.168.4.1`.
   - Zero external CDNs or apps are required—all UI assets are served directly from the ESP32-S3 Flash.
4. **Authentication for Control Actions**: Viewing live telemetry is read-only. Mutating actions (starting calibration, recording WAV, changing settings, rebooting) require entering the device API token in the Settings / Auth header prompt (`Authorization: Bearer <token>`).

## 2. Live Analyzer Landing Page (Optimized for 1366×768+)
The default **Live Analyzer** screen puts primary metrology above the fold:
- **Header Bar**: Shows `IEC 61672 Class 1 Design Target` badge, active operating mode, calibration status badge (`FACTORY ESTIMATE` / `MODE B` / `MODE C`), WebSocket connection status, and **Terminal** drawer toggle.
- **Primary Measurement Strip**: Three equally prominent cards for **$L_{\text{Aeq}}$ (dBA)**, **$L_{\text{Zeq}}$ (dBZ)**, and **$L_{\text{Ceq}}$ (dBC)** with interval selector (`1s`, `10s`, `60s`, `15m`, `1h`, `session`), `Rolling` vs `Fixed` toggle, elapsed/partial indicator, and expanded uncertainty `± U dB` when available.
- **Secondary Metric Strip**: Live `LAF`, `LAS`, `LAFmax`, `LCpeak`, `L90`, `LAE`, `LCeq−LAeq`, `48 kHz` rate, sample coverage, dropped samples, and active `QualityFlags`.
- **Three Primary Laboratory Charts**:
  1. **31-Band One-Third-Octave Spectrum** (20 Hz–20 kHz): Visually highlights the validated target range ($63\text{ Hz}$–$8\text{ kHz}$) versus extended bands ($20\text{–}50\text{ Hz}$, $10\text{–}20\text{ kHz}$). Supports Z/A/C weighting overlay, 1s/60s/session view, peak hold, raw-vs-calibrated comparison, interactive cursor, freeze, zoom/pan, fullscreen, and CSV/PNG export.
  2. **FFT Spectrum** (4096-pt default): Linear/log frequency axis, `dBFS` / `dB SPL` / `PSD` unit toggle, harmonic peak markers, cursor, freeze, peak hold, and export.
  3. **Time-Domain Waveform & WAV Recording Bar**: Min/max peak-preserving oscilloscope (`10 ms` to `10 s`), raw/cal/A/C tap, trigger, clip/gap markers, plus direct **Record / Stop / Duration / Download WAV / Playback** controls right alongside the waveform.
- **Lower Multimodal Strip**: Environmental sound classification (`label`, confidence, `MODEL_NOT_INSTALLED` or prototype status), OV5640 camera preview with ROI & virtual counting line, 4-class vehicle counts (`motorcycle`, `car`, `van`, `heavy_vehicle`), acoustic event log, health summary, and MQTT status.

## 3. Navigation Pages
- **Live Analyzer**: Primary real-time SLM & multimodal dashboard.
- **Calibration**: 10-step Guided Calibration Wizard (Modes A/B/C), profile history/rollback/export, plus an optional browser Web Audio **Reference Signal Library** (clearly labeled as uncalibrated loudspeaker excitation, not a substitute for an IEC 60942 calibrator).
- **Acoustics & Intelligence**: Percentiles ($L_{10}, L_{50}, L_{90}, L_{95}$), $L_{\text{day}}/L_{\text{evening}}/L_{\text{night}}/L_{\text{den}}$, tonal/impulsive/LF diagnostics, spectrogram/waterfall, and event timelines.
- **Vision & Fusion**: OV5640 QVGA preview, ROI/counting-line editor, vehicle counter, and temporal-correlation fused event feed.
- **Soundscape**: Coarse $0.002^\circ$ (~222 m) privacy-preserving observed-cell map (GPS-gated, never persists exact coordinates).
- **Recordings & History**: Manage lossless PCM24 WAV clips and export CRC32-verified measurement journals (CSV/JSON).
- **Standards & Requirements**: Live embedded view of SUARA's requirements, standards registry, GUM uncertainty budget, and `DIGITAL_SELF_TEST` results.
- **Resources & Health**: Real-time internal SRAM, Octal PSRAM, DMA blocks, Core 0/1 CPU load, DSP execution latency vs $10.667\text{ ms}$, and Resource Governor state.
- **Settings & Report**: Wi-Fi/MQTT/mode configuration, time sync, token management, and printable HTML measurement reports.

## 4. Collapsible Engineering Terminal Drawer
Click **Terminal** in the top bar on any page (or connect over USB Serial/JTAG at 115200 baud) to run live CLI commands (`help`, `status`, `audio status`, `slm status`, `cal status`, `selftest`, `resource status`, etc.). See [TERMINAL_COMMANDS.md](TERMINAL_COMMANDS.md).
