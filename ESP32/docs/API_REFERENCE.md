# SUARA HTTP REST, WebSocket & MQTT API Reference

## 1. Authentication & Security Model
- **Read-Only Telemetry Endpoints (`GET`)**: Accessible on the local LAN/SoftAP without modifying instrument state.
- **Mutating / Control Endpoints (`POST`, `DELETE`)** (calibration, WAV recording, settings, mode switch, reboot, mutating terminal commands): Require token authentication via HTTP header:
  - `Authorization: Bearer <device_token>` OR `X-SUARA-Token: <device_token>`
- **No Cloud/CDN Dependency**: All responses and static assets are served locally by ESP-IDF `esp_http_server`. Static web files are gzip-compressed (`Content-Encoding: gzip`).

---

## 2. HTTP REST Endpoints

### Core Instrument & Live Metrology
| Method & Path | Auth | Description & Key Payload Fields |
| :--- | :---: | :--- |
| `GET /api/status` | No | Device ID, firmware version, operating mode, `cal_mode`, `cal_profile_id`, `uptime_s`, Wi-Fi/MQTT/GPS/camera/SD states, `governor_state`, `post_status`, `quality_flags[]`. |
| `GET /api/metrics` | No | Single-source-of-truth `MeasurementRecord` JSON (`null` whenever invalid/unavailable — never fake `0.0`): `laeq`, `lzeq`, `lceq`, `interval`, `window_mode`, `partial`, `elapsed_s`, `uncertainty_db`, `laf`, `las`, `lafmax`, `lcpeak`, `l10`, `l50`, `l90`, `l95`, `lae`, `lc_minus_la`, `sample_rate_hz`, `duration_s`, `samples_expected`, `samples_acquired`, `samples_lost`, `samples_clipped`, `coverage_pct`, `quality_flags[]`, `octave_31:{z[],a[],c[],raw[],peak_hold[],valid_mask[],weighting,window}`, `tonal_prominence_db`, `lf_indicator`, `audio_class:{label,confidence,status,ambiguous,top3[]}`, `vision:{available,fps,counts:{motorcycle,car,van,heavy_vehicle,total},tracks[]}`, `events[]`, `mqtt:{connected,topic,tx_ok,tx_err,queued}`. |
| `POST /api/metrics/config` | Yes | Configure `interval`, `window_mode`, `octave_weighting`, `octave_window`, `fft_size`, `fft_unit`, `waveform_source`, `waveform_timebase_ms`, `trigger_level`, `reset_peak_hold`, `reset_session`. |

### Calibration, Standards, Requirements & Self-Test
| Method & Path | Auth | Description |
| :--- | :---: | :--- |
| `GET /api/calibration/status` | No | Active `CalibrationProfile` metadata, wizard step state, tone lock, stability, drift history, GUM budget. |
| `POST /api/calibration/step` | Yes | Drives 10-step Mode B/C calibration wizard (`start`, `capture_ambient`, `detect_tone`, `fit`, `import_csv`, `optimize_sos`, `validate`, `activate`, `rollback`, `cancel`). |
| `GET /api/calibration/export` | No | Downloads active CRC32-signed `CalibrationProfile` JSON. |
| `GET /api/standards` | No | Embedded standards registry (`IEC 61672 Class 1 Design Target`, `STANDARD_TEXT_REQUIRED`, `NOT_VERIFIED` safety/EMC items). |
| `GET /api/requirements` | No | Embedded requirement summary across all 13 domains (`ACQ`..`SYS`). |
| `POST /api/selftest` | Yes | Runs isolated `DIGITAL_SELF_TEST` (never leaks to MQTT/journal) and returns numerical pass/fail report. |

### Intelligence, Vision, Soundscape, Recordings, History & System
| Method & Path | Auth | Description |
| :--- | :---: | :--- |
| `GET /api/intelligence` | No | Historical trends, percentile histogram, waterfall/spectrogram slices, acoustic event & classification timeline. |
| `GET /api/camera/frame` | No | Returns latest OV5640 QVGA JPEG (`image/jpeg`) or `503 Service Unavailable` JSON `{"error":"CAMERA_UNAVAILABLE"}`. |
| `GET /api/vision/status` | No | Vision pipeline mode (`HYBRID_CLASSIFIED` / `PRESENCE_COUNT_ONLY`), FPS, ROI, counting line, per-class counts, active tracks (`speed_calibrated: false`), temporal-correlation fused events. |
| `POST /api/vision/config` | Yes | Updates ROI rectangle, virtual counting line coordinates, sensitivity, and operating mode. |
| `GET /api/soundscape` | No | Coarse $0.002^\circ$ (~222 m) energy-averaged acoustic cells (never exports exact GPS coordinates). |
| `POST /api/soundscape/assessment` | Yes | Stores optional manual survey metadata / site notes alongside coarse cells. |
| `GET /api/recordings` | No | Lists stored PCM24 48 kHz WAV clips, durations, sizes, storage capacity, and max recordable duration. |
| `POST /api/recordings/start` | Yes | Starts bounded PCM24 WAV recording (`duration_s`, `target`: `sd\|psram\|stream`). |
| `POST /api/recordings/stop` | Yes | Stops active recording and finalizes RIFF header + JSON sidecar. |
| `GET /api/recordings/download?id=<id>` | No | Streams lossless PCM24 WAV (`audio/wav`). |
| `DELETE /api/recordings?id=<id>` | Yes | Deletes a stored recording and its sidecar metadata. |
| `GET /api/history?format=json\|csv` | No | Exports CRC32-verified measurement journal records. |
| `GET /api/resources` | No | Real-time Resource Governor state, internal SRAM, Octal PSRAM, DMA free blocks, Core 0/1 CPU, DSP latency vs 10.667 ms. |
| `GET /api/settings` / `POST /api/settings` | Read / Yes | Reads or updates Wi-Fi, MQTT broker/TLS/auth, device ID, operating mode, clock sync, and API token. |
| `POST /api/system/reboot` | Yes | Gracefully flushes storage and reboots ESP32-S3. |
| `GET /api/report` | No | Generates printable standalone HTML measurement & calibration audit report. |

---

## 3. WebSocket Protocols

### `/ws/telemetry` (Live Metrics & Binary High-Rate Streams)
- **JSON Text Frames**:
  ```json
  { "type": "metrics|status|vision|event", "data": { ... } }
  ```
- **Binary Little-Endian High-Rate Frames** (16-byte header + typed payload):
  | Offset | Type | Field | Notes |
  | :-: | :--- | :--- | :--- |
  | 0 | `uint16_t` | `magic` | `0x5355` (`"SU"`) |
  | 2 | `uint8_t` | `frame_type` | `1` = FFT `float32[count]`, `2` = Waveform min/max `int16[count*2]`, `3` = 31-band fast `float32[31]` |
  | 3 | `uint8_t` | `flags` | bit0=calibrated, bit1=clipping, bit2=sample_gap, bit3=invalid |
  | 4 | `uint32_t` | `seq` | Monotonic frame sequence number |
  | 8 | `uint32_t` | `sample_rate_hz` | `48000` |
  | 12 | `uint16_t` | `count` | Number of bins or min/max pairs |
  | 14 | `uint16_t` | `meta` | FFT size or samples-per-bin |
  | 16+ | payload | data | Contiguous little-endian binary payload |

### `/ws/terminal` (Live Engineering Console)
- **Client → Server**: `{"type":"cmd","cmd":"slm status"}` (or raw text line)
- **Server → Client**: `{"type":"out","severity":"info|warn|error|ok|debug","ts_ms":123456,"text":"..."}`

---

## 4. MQTT Telemetry Contracts

### A. Legacy Backward-Compatible Topic: `kebisingan/alat1` (QoS 1)
Preserves the exact 41-field schema from `New_Software/config/telemetry.py` and `services/telemetry.py`:
- **10 Scalar Fields**: `no_dev` (`"dev_001"` or configured device ID), `tanda` (int seq), `leq_total_weighted_a`, `leq_total_weighted_c`, `calib_mode` (`0`=streaming/min, `1`=calibration/sec), `leq_total` (LZeq), `lat`, `lon`, `gps_valid` (bool), `batt`.
- **31 Frequency Fields**: `freq_00020`, `freq_00025`, `freq_00031_5`, `freq_00040`, `freq_00050`, `freq_00063`, `freq_00080`, `freq_00100`, `freq_00125`, `freq_00160`, `freq_00200`, `freq_00250`, `freq_00315`, `freq_00400`, `freq_00500`, `freq_00630`, `freq_00800`, `freq_01000`, `freq_01250`, `freq_01600`, `freq_02000`, `freq_02500`, `freq_03150`, `freq_04000`, `freq_05000`, `freq_06300`, `freq_08000`, `freq_10000`, `freq_12500`, `freq_16000`, `freq_20000`.
- **Safety Gate**: Never publishes `NaN`/`Inf` or fake `14.9 dBZ` on dead/invalid intervals; invalid intervals are skipped on the legacy topic and reported honestly on v2.

### B. Versioned Schema v2 Topics: `suara/{device_id}/*` (QoS 1 + LWT)
- `suara/{device_id}/measurement` — Broadband $L_{\text{Aeq}}/L_{\text{Zeq}}/L_{\text{Ceq}}$, F/S, $L_{\text{Cpeak}}$, percentiles, $L_{\text{AE}}$, uncertainty, `quality_flags[]`, JSON `null` when invalid.
- `suara/{device_id}/octave` — 31-band Z/A/C levels, `valid_mask`, diagnostic band-sum cross-check.
- `suara/{device_id}/event` — Acoustic threshold events, tonal/impulsive detections, and `TEMPORAL_CORRELATION_ONLY` multimodal fused events.
- `suara/{device_id}/health` — Resource Governor state, heap/PSRAM, DSP latency, sample loss/clip counters, uptime, LWT online/offline status.
- `suara/{device_id}/calibration` — Active profile ID, mode, CRC32, expiry, drift check updates.
- `suara/{device_id}/standards` — Design-target and verification status metadata.
