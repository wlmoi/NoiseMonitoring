# SUARA Calibration Drift Tracking & Pre/Post-Check Report

- **Status**: Drift tracking software (`CalibrationProfile::drift_from_previous_db`, `CalibrationProfile::valid_until_epoch_s`, `QF_PROFILE_EXPIRED`, `CalibrationEngine::rollback()`) is **Implemented & Numerically Verified (`T08`)**.
- **Physical Drift Data**: **HARDWARE PENDING** — Long-term physical MEMS sensitivity drift (pre/post-measurement 1 kHz acoustic calibrator checks over 24 h / 30 days / thermal cycles) has NOT yet been collected on physical ESP-0100 + INMP441 hardware.
- **Configured Operational Guardrails**:
  - Mode B computes exact signed drift (`new_sens - prev_sens`) relative to previous active profile.
  - Failed or unstable calibration attempts (> 0.20 dB pp instability, SNR < 20 dB, clipping, dropped samples, or > 0.25 dB independent validation error) are atomically rejected without modifying the active profile.
  - Expired profiles automatically raise `QF_PROFILE_EXPIRED` in `MeasurementRecord::quality_flags`.
