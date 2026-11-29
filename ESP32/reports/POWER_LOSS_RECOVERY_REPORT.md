# SUARA Power-Loss Recovery & Storage Integrity Report

- **Verification Test**: `test_platform_and_ai.exe` (`P02_PowerLossRecovery_Journal_And_CalNVS`).
- **Append-Only Measurement Journal (`DataLogger`)**:
  - Fixed-size binary `JournalRecord` protected by magic header (`0x53554152`), schema version, monotonic sequence number, and IEEE 802.3 CRC32.
  - **Simulated Brownout Test**: Appended 5 valid records -> injected 37 truncated/corrupted bytes at EOF simulating abrupt power loss mid-write -> reopened journal.
  - **Result**: Recovered **5 / 5** valid records (`last_valid_seq = 5`), detected and cleanly trimmed **37 corrupted tail bytes**, leaving the journal ready for immediate clean appends.
- **Dedicated `cal_nvs` Calibration Persistence (`CalibrationNvsBlob`)**:
  - Stored in dedicated 56 KiB `cal_nvs` flash partition (never mixed with high-rate logging to prevent NVS wear).
  - **Corruption Injection Test**: Flipped 1 byte in persisted profile -> `loadCalibrationProfile()` cleanly rejected the corrupted blob via CRC32 verification, preventing corrupted sensitivity/EQ parameters from ever activating.
  - **Host vs Hardware Caveat**: Tested on Windows filesystem atomic write/rename fallback; physical ESP32-S3 SPI Flash power-pull testing on SPIFFS + NVS remains `HARDWARE_PENDING`.
