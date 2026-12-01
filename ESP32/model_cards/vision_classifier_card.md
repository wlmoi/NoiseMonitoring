# Model Card — SUARA Traffic Vehicle Vision Classifier (`suara_vision_rf_v1_proto`)

## 1. Model Overview & Provenance
- **Model ID**: `suara_vision_rf_v1_proto`
- **Version**: `1.0.0-synth-proto`
- **Provenance Status**: `SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`
- **Pipeline Architecture**: Native C++17 Hybrid Computer Vision on 160x120 Grayscale (2x2 downsampled from OV5640 QVGA 320x240):
  1. Adaptive running-average background subtraction + frame-to-frame differencing
  2. Periodic full-region Sobel edge-energy comparison scan (detects **stationary/slow** vehicles with zero frame-to-frame motion!)
  3. 3x3 morphological opening + closing & 4-connected component blob extraction within configurable ROI
  4. 20-dimensional geometric + Sobel edge-density + 6-bin HOG-lite feature extraction per candidate blob
  5. Flash-resident Compact Random Forest (12 trees, max depth 7, 980 nodes, 496 leaves with Q8 probabilities)
- **Runtime Dependencies**: **Zero** (no OpenCV, no TFLite Micro, no YOLO/CNN runtime, zero per-frame heap allocation)
- **Header Artifact**: `ESP32/models/vision/suara_vision_rf_model.h`
- **Training & Export Pipeline**: `ESP32/tools/training/train_vision_classifier.py`
- **Inference & Tracking Components**: `ESP32/components/vision_classifier/`, `ESP32/components/object_tracker/`

> [!WARNING]
> **Field Deployment Disclaimer**: The workspace directory `B200/Traffic-CV/dataset/` contained only an empty YOLO schema (`data.yaml` with 0 images). All reported metrics come from a controlled synthetic 160x120 grayscale roadside silhouette benchmark with actual background-subtraction segmentation, shadows, and optical/sensor noise. When uncalibrated for a specific roadside camera mounting angle/height, operate in explicit `PRESENCE_COUNT_ONLY` mode until site frames are collected and retrained via `train_vision_classifier.py --dataset-dir <path>`.

## 2. Target 4-Class Schema (+ Explicit Fallback)
| ID | Label | Visual Prototype Cues |
|---:|---|---|
| 0 | `motorcycle` | Small area, narrow upright rider+bike silhouette, lower fill ratio & upper-to-lower width ratio |
| 1 | `car` | Medium width, lower height, tapered windshield/cabin roof silhouette |
| 2 | `van` | Mid-length taller boxy profile, high upper-half fill ratio, flat roof |
| 3 | `heavy_vehicle` | Large long/tall boxy truck/bus silhouette, strong horizontal/vertical box panel edges |
| 4 | `unknown` | Emitted when confidence < 0.45, model unloaded (`MODEL_NOT_INSTALLED`), or mode = `PRESENCE_COUNT_ONLY` |

## 3. Benchmark Performance (Synthetic Roadside Prototype Only)
- **Dataset**: 960 synthesized 160x120 grayscale frames (240/class) across **12 disjoint camera-lighting/scale sessions** (640 train, 160 val, 160 test; zero leakage), segmented via actual `|I - BG| > 20` + 3x3 morphological open/close.
- **Test Metrics (Disjoint Sessions 10–11, N=160)**:
  - Overall Test Accuracy: **84.38%** | Macro-F1: **0.8437** (Validation Macro-F1: **0.8817**)
  - `motorcycle`: Precision 0.9302, Recall 1.0000, F1 **0.9639**
  - `car`: Precision 0.8500, Recall 0.8500, F1 **0.8500**
  - `van`: Precision 0.6957, Recall 0.8000, F1 **0.7442** (primary overlap boundary between large cars and light trucks)
  - `heavy_vehicle`: Precision 0.9355, Recall 0.7250, F1 **0.8169** (10 smaller/distant heavy vehicles misclassified as `van`)
- **Python vs C++17 Q8 Deployment Parity**: **12/12 (100%)** class match across golden test vectors, max probability delta **`0.000500`**.

## 4. Embedded Resource Footprint
- **Model Flash (`const` rodata)**: **13,904 bytes** (13.58 KiB)
- **Classifier Object Internal SRAM (`sizeof(VisionClassifier)`)**: **72 bytes**
- **Working Buffers (`VisionWorkingBuffers`, PSRAM via `EXT_RAM_BSS_ATTR` or external pointer)**: **134,400 bytes** (131.25 KiB = 1.60% of 8 MiB Octal PSRAM)
- **Object Tracker Internal SRAM (`sizeof(ObjectTracker)`)**: **2,216 bytes**
- **Measured Host C++17 Latency (`g++ -O2`)**: **0.366 ms/frame** (full 160x120 hybrid pipeline) + **0.71 us/frame** (tracker)
- **Estimated ESP32-S3 240 MHz Latency**: **~13.4 ms/frame** (~6.7% Core 0 CPU at 5 FPS)

## 5. Safety, Privacy & Scientific Guardrails
- **No Uncalibrated Speed Claims**: `ObjectTracker` uses constant-velocity Kalman-lite prediction in pixels/second solely for inter-frame association (`speed_calibrated` is hardcoded `false`).
- **No Spatial Audio Localization**: Multimodal `SensorFusion` associates visual counts with acoustic peaks strictly as `TEMPORAL_CORRELATION_ONLY` or `UNRESOLVED_OVERLAPPING_SOURCES`.
- **Degradation Priority**: Under `RESOURCE_CONSTRAINED` / `PRECISION_PROTECTION`, the Resource Governor throttles or disables OV5640 capture and vision processing first so 48 kHz acoustic metrology is never starved.
- **Privacy**: Reduced 160x120 grayscale processing cannot resolve license plates or facial identities; raw video is never persisted by default.
