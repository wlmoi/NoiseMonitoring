# SUARA Real-Time DSP Deadline Analysis Report (10.667 ms Budget)

## Fundamental Real-Time Constraint
- Sampling rate: **48,000 Hz** | Block size: **512 samples**
- Hard real-time block period (deadline): **512 / 48,000 = 10.6667 ms (10,666.67 us)**

## Measured Host Benchmark (`test_dsp_metrology.exe` T11 — 1,000 Continuous Blocks)
- **Mean block execution time (host x86_64 MinGW `-O2`)**: **207.00 us**
- **Median (p50)**: **102.50 us**
- **p95 (includes 4096-pt FFT hop frames)**: **570.50 us**
- **Worst-case observed (max)**: **969.30 us**

## ESP32-S3 240 MHz Target Projection & Caveat
- Built cleanly with `espressif/esp-dsp` PIE SIMD (`CONFIG_DSP_OPTIMIZED=y`) linked into `suara_esp32s3.bin`.
- **Honest Caveat**: Host timings do **NOT** prove ESP32-S3 real-time execution! On-target measurement via `test_suara_firmware.cpp` and live `benchmark` CLI command after flashing COM9 remains **`HARDWARE_PENDING`**.
