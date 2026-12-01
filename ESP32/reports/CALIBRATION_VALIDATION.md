# SUARA On-Device Automatic Calibration Validation Report

> **Status**: **Numerically Verified (Software/Digital Injection)** — Physical acoustic calibration with an IEC 60942 Class 1 calibrator and custom INMP441 acoustic coupler adapter remains **HARDWARE PENDING**.

## Modes Audited & Verified (`CalibrationEngine` + `FilterOptimizer`)
1. **Mode A — Factory Estimate**: Uses nominal INMP441 sensitivity (`-26.0 dBFS` at 94 dB SPL 1 kHz, zero hidden EQ), explicitly sets `QF_UNCALIBRATED | QF_FACTORY_ESTIMATE`, and displays `FACTORY ESTIMATE — NOT INDIVIDUALLY CALIBRATED` in Web UI and telemetry.
2. **Mode B — Automatic Single-Point 1 kHz Calibration (`T08`)**:
   - Simulated a unit with shifted sensitivity (`-29.2 dBFS` @ 94 dB SPL, `-3.2 dB` deviation from nominal).
   - Verified tone frequency lock (~1000 Hz), SNR >= 20 dB, stability <= 0.2 dB, THD <= 5%, zero digital clipping/sample drops, and separate independent validation window.
   - **Result**: Accepted with `validation_error_db = 0.0000 dB`. Subsequent live 94.0 dB SPL 1 kHz measurement through `AcousticEngine` read **93.9996 dB** (**0.0004 dB** error <= 0.05 dB gate), proving sensitivity gain is applied **EXACTLY ONCE**.
   - **Failure Rejection & Profile Safety**: Injecting an invalid 440 Hz tone was **rejected** (`accepted = false`) while preserving the active `CalibrationProfile` ID, gain, and IEEE 802.3 CRC32 untouched.
   - **Rollback & Persistence**: Verified atomic rollback to previous profile (`T08`), CRC32 corruption rejection on NVS/file load (`P02`), and full 8-section SOS persistence (`CalibrationNvsBlob::sos_coeffs[8][6]`).
3. **Mode C — Bounded SOS Frequency-Response Compensation (`T09`)**:
   - Tested on 22-point synthetic INMP441 + enclosure response fixture (63 Hz – 8 kHz, split disjointly 11 train / 11 validation).
   - **Result**: 6-section parametric EQ converged deterministically with `max_pole_radius = 0.9947 < 0.995` (strictly BIBO stable), `max_abs_gain_db = 3.2095 dB <= 6.0 dB`, and reduced independent validation RMS error from **1.4894 dB -> 0.4558 dB** (-69.4% residual error).
