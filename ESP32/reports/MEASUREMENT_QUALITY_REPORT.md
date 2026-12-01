# SUARA Measurement Quality & Data Integrity Report

## 18 Mandatory `QualityFlagBits` Verification
All 18 flags in `suara_common_types.h` (`QF_UNCALIBRATED` through `QF_STORAGE_FAILURE`) are implemented in `AcousticEngine::evaluate_quality_flags()`, serialized as human-readable string arrays in `telemetry.cpp` (`formatQualityFlagsArray()`), and rendered as explicit status badges in the Web UI.

## Verified Honesty & Integrity Safeguards
- **Zero Fake `0.0 dB` on Silence or Invalid Audio**: Verified in `T04` (silence returns `NAN` for primary LAeq/LZeq/LCeq and 1/3-octave bands) and `P03` (schema v2 emits JSON `null`; legacy `kebisingan/alat1` refuses publish rather than injecting `0.0` or `14.91 dBZ`).
- **Filter Settling Exclusion**: Verified in `T04` and `T05` (`QF_FILTER_SETTLING` active during initial startup transient; excluding startup impulse eliminates +0.33 dB false `LCpeak` overshoot).
- **Sample Loss & DMA Overrun Propagation**: Verified in `T04` (`dropped_samples_total > 0` sets `QF_SAMPLE_LOSS`, `dma_overruns_total > 0` sets `QF_DMA_OVERRUN`).
- **Clock & Sync Transparency**: Unsynchronized wall clock sets `QF_TIME_UNSYNCHRONIZED` and `epoch_ms = 0`.
- **Self-Test Quarantine**: `DIGITAL_SELF_TEST` sets `record.self_test_active = true` to prevent synthetic signals from polluting live field telemetry or journals.
