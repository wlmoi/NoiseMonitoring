# SUARA End-to-End Telemetry Validation Report

## Single Source of Truth Architecture
Verified that `telemetry.cpp`, `data_logger.cpp`, `web_server.cpp`, and `terminal.cpp` ALL consume the single `suara::MeasurementRecord` produced by `AcousticEngine::process_block()` — zero duplicate SPL/Leq calculations exist in telemetry, Web server, or frontend JavaScript.

## Verified Telemetry Channels (`test_platform_and_ai.exe` P03 + `test_web_assets.py`)
1. **Legacy MQTT (`kebisingan/alat1`, QoS 1)**:
   - Preserves all 41 fields (`no_dev`, `tanda`, `leq_total_weighted_a`, `leq_total_weighted_c`, `calib_mode`, `leq_total`, `lat`, `lon`, `gps_valid`, `batt`, + all 31 `freq_*` keys including `freq_00031_5`).
   - Verified refusal to publish (`publishable = false`) when inputs are `NAN`/invalid (preventing fake `0.0 dB` or `14.91 dBZ` packets).
2. **Schema v2 MQTT (`suara/{device_id}/{measurement,octave,event,health,calibration,standards}`)**:
   - Emits valid RFC 8259 JSON with explicit `null` for `NAN`/unavailable fields (`"laeq":null`, `"lzeq":null`, `"lceq":null`), `quality_flags` array, `cal_profile_id`, and `schema_version: 2`.
   - Configurable broker host/port/auth/TLS (zero hardcoded `localhost`), bounded offline queue, and Last Will & Testament (LWT).
3. **WebSocket Binary Telemetry (`/ws/telemetry`)**:
   - Verified 16-byte little-endian binary header (`magic = 0x5355`, `frame_type` 1=FFT float32, 2=Waveform int16 min/max, 3=Octave31 float32) end-to-end between C++ `encodeWsBinaryFft()` (`P03`) and JS decoder (`test_frontend_logic.mjs`).
