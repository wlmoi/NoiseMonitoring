# SUARA Edge AI & Computer Vision Model Memory Report

## 1. Exact Measured Memory Footprint (`sizeof` + Exported Model Descriptors)
All byte counts below were measured directly from compiled C++17 `sizeof(...)` and generated model headers (`suara_audio_rf_model.h`, `suara_vision_rf_model.h`) via `verify_edge_ai.cpp`:

| Component / Artifact | Flash `.rodata` (Bytes) | Internal SRAM (Bytes) | Octal PSRAM (Bytes) | Per-Frame Heap Alloc | Notes |
|---|---:|---:|---:|---:|---|
| `suara_audio_rf_model.h` (16 trees, 1,266 nodes, 641 leaves) | **23,268** | 0 | 0 | **0 B** | 12 B/node + 12 B/leaf Q8 + tree slices + norm vectors |
| `AudioClassifier` instance (`sizeof`) | — | **88** | 0 | **0 B** | Holds pointer, config, and 12-float EMA smoothing state |
| `suara_vision_rf_model.h` (12 trees, 980 nodes, 496 leaves) | **13,904** | 0 | 0 | **0 B** | 12 B/node + 4 B/leaf Q8 + tree slices |
| `VisionClassifier` instance (`sizeof`) | — | **72** | 0 | **0 B** | Lightweight handle; points to PSRAM working buffers |
| `VisionWorkingBuffers` (`160x120` x 5 u8 + 1 u16) | 0 | 0 *(on ESP32-S3)* | **134,400** | **0 B** | Placed in PSRAM via `EXT_RAM_BSS_ATTR` or external `MALLOC_CAP_SPIRAM` pointer |
| `ObjectTracker` instance (`sizeof`, `MAX_TRACKS=24`) | 0 | **2,216** | 0 | **0 B** | Fixed track table + session/frame count summaries |
| `SensorFusion` instance (`sizeof`, 32-event ring) | 0 | **6,624** | 0 | **0 B** | Fixed audio/visual/fused observation ring buffers |
| **Total SUARA AI + CV + Tracking + Fusion** | **37,172 B (36.30 KiB)** | **9,000 B (8.79 KiB)** | **134,400 B (131.25 KiB)** | **0 B** | **Zero runtime heap fragmentation!** |

## 2. Utilization Relative to ESP32-S3 N16R8 Budgets
| Resource | ESP32-S3 N16R8 Total | SUARA AI/CV/Fusion Usage | % of Total Chip Resource | Budget Headroom Assessment |
|---|---:|---:|---:|---|
| **Flash (16 MiB)** | 16,777,216 B | 37,172 B *(model data)* | **0.22%** | Massive headroom (vs ~528 KiB+ for TFLM + CNNs) |
| **Internal SRAM (512 KiB)** | 524,288 B | **9,000 B** (+ ~4 KiB task stack) | **~2.5%** | Leaves >95% SRAM for I2S DMA, DSP, Wi-Fi, HTTP/MQTT |
| **Octal PSRAM (8 MiB)** | 8,388,608 B | **134,400 B** *(working bufs)* | **1.60%** | Leaves >98% PSRAM for camera FB, WAV buffer & history |

## 3. Working Buffer Breakdown (`VisionWorkingBuffers = 134,400 B`)
Each buffer covers `kVisionMaxPixels = 160 * 120 = 19,200` pixels:
- `bg_model[19,200]` (`uint8_t`): 19,200 B — running-average background luminance
- `bg_edge[19,200]` (`uint8_t`): 19,200 B — background Sobel edge magnitude reference (for stationary vehicle detection)
- `prev_frame[19,200]` (`uint8_t`): 19,200 B — previous grayscale frame for motion differencing
- `fg_mask[19,200]` (`uint8_t`): 19,200 B — binary foreground mask
- `morph_tmp[19,200]` (`uint8_t`): 19,200 B — 3x3 erosion/dilation scratch plane
- `label_map[19,200]` (`uint16_t`): 38,400 B — 4-connected component label map

## 4. Comparison vs Rejected TFLite Micro / Heavy CNN Stack
| Architecture | Model + Runtime Flash | Peak Internal SRAM / Arena | PSRAM | Heap Fragmentation Risk |
|---|---:|---:|---:|---|
| **SUARA Native C++17 RF + Hybrid CV (Deployed)** | **~37 KiB** (model) + ~12 KiB code | **~9 KiB** | **131 KiB** | **Zero (static preallocation)** |
| Rejected TFLM Audio DS-CNN + Vision FOMO-MobileNetV2 | ~528 KiB models + ~240 KiB TFLM lib | ~96–180 KiB tensor arenas | ~420 KiB+ | High if arenas dynamically resized |
