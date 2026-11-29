# Engineering Terminal Command Reference

SUARA runs a single shared validated command registry (`components/terminal/`) accessible identically over:
1. **WebSocket Terminal Drawer** (`/ws/terminal` in the embedded Web UI on every page)
2. **USB Serial / JTAG Console** (ESP32-S3 GPIO19/20, 115200 baud, newline-terminated)

Commands are parsed safely with bounded argument buffers and return structured severity levels (`ok`, `info`, `warn`, `error`, `debug`).

## 1. System & Platform Commands

| Command | Description |
| :--- | :--- |
| `help [cmd]` | List all registered commands or display usage for a specific command. |
| `status` | Concise summary of operating mode, calibration state, audio health, Wi-Fi/MQTT, camera, SD, and Resource Governor state. |
| `version` | Firmware version, build timestamp, ESP-IDF version, and schema versions. |
| `sysinfo` | Chip model (ESP32-S3), CPU frequency (240 MHz), Flash (16 MiB), Octal PSRAM (8 MiB), MAC/device ID, reset reason. |
| `uptime` | Monotonic system uptime and wall-clock synchronization state. |
| `heap` | Internal SRAM free, minimum free watermark, largest contiguous free block, and DMA-capable heap. |
| `psram` | 8 MiB Octal PSRAM total, free, min watermark, and largest block. |
| `tasks` / `tasks stack` | Active FreeRTOS tasks, core affinity (Core 0 vs Core 1), priority, and stack high-water marks. |
| `pins` | Prints active ESP-0100 GPIO assignment table and provisional status markers. |
| `health` | Comprehensive Power-On Self-Test (POST) and subsystem health summary. |
| `diagnostics` | Aggregated audio integrity, DSP latency, memory, radio, camera, and storage diagnostic report. |
| `benchmark` | Measures Core 1 512-sample DSP block latency (vs 10.667 ms deadline) and native AI inference latency. |
| `selftest` | Runs isolated `DIGITAL_SELF_TEST` (synthetic 1 kHz / weighting / 31-band / FFT verification); never leaks into live MQTT/logs. |
| `reboot` | Flushes journal/NVS safely and restarts ESP32-S3 (requires auth token on WebSocket). |

## 2. Audio Acquisition, SLM, Weighting, Octave, FFT & Waveform Commands

| Command | Description |
| :--- | :--- |
| `audio status` | Sample rate (48 kHz), acquired/processed/lost/clipped counters, DMA overruns, zero-percent, lag-1 correlation, bit-flip anomaly count. |
| `audio reset` | Resets integrity counters (non-destructive to calibration). |
| `slm status` | Live $L_{\text{Aeq}}, L_{\text{Zeq}}, L_{\text{Ceq}}$, $L_{\text{AF}}$, $L_{\text{AS}}$, $L_{\text{AFmax}}$, $L_{\text{Cpeak}}$, $L_{10}/L_{50}/L_{90}/L_{95}$, $L_{\text{AE}}$, interval & active `QualityFlags`. |
| `slm interval <1s\|10s\|60s\|15m\|1h\|session>` | Switches active display/integration interval. |
| `slm window <fixed\|rolling>` | Selects fixed non-overlapping vs rolling integration window. |
| `slm reset` | Resets session energy accumulators, max/min holds, and percentile histogram. |
| `weighting status` | Displays active A/C/Z filter status, DC blocker pole, and digital verification margins. |
| `octave status` | Prints all 31 base-10 one-third-octave band levels (20 Hz–20 kHz) with validated (`63 Hz–8 kHz`) vs extended tags and diagnostic band-sum cross-check. |
| `octave weighting <Z\|A\|C>` | Selects octave display weighting mode. |
| `octave reset` | Clears 31-band peak-hold envelope. |
| `fft status` | Active FFT size (default 4096), bin resolution ($\Delta f = 11.71875\text{ Hz}$), Hann ENBW, top parabolic peaks, harmonics, and spectral descriptors. |
| `fft size <1024\|2048\|4096\|8192>` | Configures FFT length. |
| `waveform status` | Active waveform tap (raw/cal/A/C), timebase (10 ms–10 s), RMS, peak, clip/gap markers. |
| `noise floor` / `noise status` | Displays adaptive noise floor tracker, LF indicator ($L_{\text{Ceq}} - L_{\text{Aeq}}$), tonal prominence, and impulsive event status. |

## 3. Calibration & Uncertainty Commands

| Command | Description |
| :--- | :--- |
| `cal status` | Active calibration mode (Mode A/B/C), profile ID, sensitivity gain, SOS EQ section count, valid level/frequency range, expiry, CRC32 status, and GUM $U_{k=2}$. |
| `cal start <mode_b\|mode_c> [ref_db]` | Enters `CALIBRATION` mode (sets `calib_mode=1`, suspends normal survey alerts) and starts guided workflow. |
| `cal step` / `cal validate` | Advances calibration step or runs independent holdout validation gate. |
| `cal apply` / `cal rollback` | Activates validated candidate into `cal_nvs` or rolls back to previous valid profile. |
| `cal drift <measured_1khz_db>` | Logs pre/post-survey 1 kHz calibrator drift check. |
| `cal export` | Prints active `CalibrationProfile` JSON with CRC32 and validation summary. |

## 4. Recording, Storage, Camera, Edge AI, Fusion & Network Commands

| Command | Description |
| :--- | :--- |
| `record status` | Active WAV recording state, target (PSRAM/SD/HTTP), elapsed time, bytes written, remaining capacity. |
| `record start [sec]` / `record stop` | Starts/stops lossless 24-bit 48 kHz mono WAV recording (144 kB/s). |
| `storage status` | LittleFS & MicroSD mount state, total/used/free bytes, journal CRC32 health. |
| `camera status` | OV5640 probe state (`READY` or `CAMERA_UNAVAILABLE`), QVGA resolution, FPS, PSRAM framebuffer usage. |
| `camera capture` | Triggers single diagnostic QVGA frame capture. |
| `ai status` | Acoustic & vision classifier provenance (`SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED` / `MODEL_NOT_INSTALLED`), active class, confidence, inference latency. |
| `fusion status` | Multimodal `TEMPORAL_CORRELATION_ONLY` fusion summary, recent fused events, overlapping-source flags. |
| `wifi status` | STA/SoftAP mode, SSID, IP address, RSSI, mDNS hostname. |
| `mqtt status` | Broker URI, connection state, legacy `kebisingan/alat1` + v2 `suara/{id}/*` TX/error/offline-queue counts. |
| `mqtt test` | Triggers a diagnostic health publish check (never injects fake SPL). |

## 5. Standards, Requirements, Quality, Clock & Resource Governor Commands

| Command | Description |
| :--- | :--- |
| `standards list` / `standards status` | Prints embedded standards registry (IEC 61672/61260 design targets, `STANDARD_TEXT_REQUIRED` notices, `NOT_VERIFIED` safety/EMC items). |
| `requirements status` | Summarizes ACQ/MET/OCT/FFT/CAL/ENV/DAT/TEL/AI/VIS/RT/UI/SYS requirement compliance status. |
| `verify digital` / `verify status` | Executes or reports Category A digital verification self-checks. |
| `quality status` | Decodes all 18 active `QualityFlags` bitmask flags with human-readable explanations. |
| `clock status` | Reports wall-clock sync source (NTP/GPS/Manual/Unsynced), monotonic timer, and estimated I2S sample-rate drift (ppm). |
| `resource status` | Real-Time Resource Governor state (`NORMAL`..`PRECISION_PROTECTION`), hysteresis timers, shed subsystems. |
| `memory status` / `cpu status` | Compact SRAM/PSRAM/DMA and Core 0 / Core 1 CPU utilization & DSP block deadline margin. |
