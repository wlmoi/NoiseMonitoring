# SUARA Full Multimodal Pipeline Benchmark Report

> **Operating Mode**: `FULL_MULTIMODAL` (Precision SLM + 31-Band + 4096-pt FFT + Audio RF-16 + OV5640 Hybrid Vision RF-12 + ObjectTracker + SensorFusion + DataLogger + Web UI + MQTT).

## Measured Build & Host C++17 Pipeline Summary
| Pipeline Stage | Host Measured Latency | Target Memory Footprint | Status |
|---|---:|---:|---|
| Core Acoustic DSP (512 samples @ 48 kHz) | 207.0 us mean / 969.3 us max | 496.2 KiB PSRAM | `TARGET_BUILT_HARDWARE_PENDING` |
| Audio RF-16 Classifier (shared features) | 1.19 us / frame | 22.7 KiB Flash / 88 B SRAM | `TARGET_BUILT_SYNTHETIC_PROTO` |
| Vision Hybrid + RF-12 (160x120 gray) | 366.0 us / frame | 13.6 KiB Flash / 131.3 KiB PSRAM | `TARGET_BUILT_SYNTHETIC_PROTO` |
| ObjectTracker (IoU + Kalman-lite) | 0.71 us / frame | 2.16 KiB SRAM | `TARGET_BUILT_NUMERIC_VERIFIED` |
| SensorFusion (temporal sync) | < 2.0 us / event | 6.47 KiB SRAM | `TARGET_BUILT_NUMERIC_VERIFIED` |
| Embedded Web UI (18 gzipped assets) | Static serve | 55.60 KiB Flash `.rodata` | `TARGET_BUILT_UNIT_TESTED` |
| **Complete Unified Firmware (`suara_esp32s3.bin`)** | — | **1,592,144 B Flash / 143,391 B DIRAM (42.0%)** | **`TARGET_BUILT_HARDWARE_PENDING`** |
