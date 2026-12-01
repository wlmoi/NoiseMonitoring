# SUARA Regression & Legacy Compatibility Verification Report

## Legacy Baseline Preservation
- **Source baseline (read-only, untouched)**: `New_Software/tests/fixtures/compatibility_baseline.json` (commit `fe54b7f3ee8627b77874a162027933040d3878c8`, firmware token SHA-256 `0362302fbd1cfd93803037d07cec3b7b896ae7593fb9b5f3cdbcfdae89897f74`).
- **Read-only audit copy**: `ESP32/legacy_reference/New_Software/`.
- `New_Software/` and `New_Software.zip` were NOT modified (`git status` verified).

## Legacy MQTT Telemetry Compatibility (`kebisingan/alat1`)
- Topic `kebisingan/alat1` preserved: **True**
- Missing legacy 31 frequency keys (including `freq_00031_5`): **0**
- Verified in `test_platform_and_ai.exe` (`P03_Telemetry_Legacy41Keys_V2NullOnInvalid_WSBinary`): exact 41 keys (`no_dev`, `tanda`, `leq_total_weighted_a`, `leq_total_weighted_c`, `calib_mode`, `leq_total`, `lat`, `lon`, `gps_valid`, `batt`, + 31 `freq_*` keys) emitted when finite; refuses publication (zero fake `0.0 dB` or `14.91 dBZ`) when invalid.

## Quantified Intentional Mathematical Corrections (vs `New_Software`)
Legacy numerical discrepancies were **intentionally corrected** in SUARA ESP32 without mutating legacy baselines:

| Legacy Defect | Quantified Legacy Error | SUARA ESP32 Behavior (Verified) |
|---|---|---|
| Peak-vs-RMS sensitivity formula (`MIC_REF_AMPL = 10^(-26/20)*(2^23-1)` vs RMS) | **-3.0103 dB** bias on all levels | Exact AES17 RMS ref `2^23 / sqrt(2)` -> **0.000001 dB** error at 94 dB SPL (`T01b`) |
| Incorrect C-weighting table above 1.6 kHz | Up to **+8.2486 dB** at 20 kHz | Independent continuous SOS C-weighting -> max error **0.0022 dB** across 20 Hz–20 kHz (`T03`) |
| Primary LAeq/LZeq/LCeq computed by band summation | Band-overlap & edge ripple distortion | Independent broadband time-domain A/C/Z filters (`T02`, `T03`); band-sum kept diagnostic-only |
| Stateless 1 s filter & `resample_poly` resets | ~ -1.5 dB attenuation at 20 Hz + block transients | Continuous stateful filters & 6-stage multirate decimators (`stream_vs_whole_diff = 0.00e+00`, `T04`) |
| Fake `0.0 dB` on silence per band -> band sum | **+14.9136 dBZ** phantom noise floor | Emits internal `NAN`, JSON `null` in v2, explicit `QualityFlags` (`T04`, `P03`) |
| `use_apll = true` in `edge.cpp` | Invalid on ESP32-S3 (no APLL hardware) | ESP-IDF v5 `driver/i2s_std.h` without APLL; verified by `verify_esp_idf_project.py` |
| Duplicate calibration gain & hardcoded `localhost` MQTT | Potential double scaling & non-standalone broker | Single sensitivity gain (`T08`), configurable broker + standalone offline mode (`P06`) |

## Automated Host Test Execution Summary
- `test_dsp_metrology.exe`: **12 / 12 PASSED** (`ESP32/evidence/test_dsp_metrology.log`)
- `test_platform_and_ai.exe`: **6 / 6 PASSED** (`ESP32/evidence/test_platform_and_ai.log`)
- `pytest ESP32/tests/web/test_web_assets.py`: **6 / 6 PASSED** + `node test_frontend_logic.mjs` **PASSED** (`ESP32/evidence/web_tests.log`)
- `verify_esp_idf_project.py`: **PASS (35/35 components, 0 CMake/API/partition/CDN defects)**
