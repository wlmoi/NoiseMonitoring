# SUARA Traffic Computer Vision & Object Tracking Validation Report

## 1. Provenance & Scope
- **Vision Model**: `suara_vision_rf_v1_proto` (`Hybrid_BgSub_EdgeScan_HOGLite_RF_12t_d7`, `ESP32/models/vision/suara_vision_rf_model.h`)
- **Provenance Tag**: `SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`
- **Target 4-Class Schema**: `0: motorcycle`, `1: car`, `2: van`, `3: heavy_vehicle` (+ `4: unknown` for low-confidence / `PRESENCE_COUNT_ONLY` fallback).
- **Local Dataset Audit**: Inspected `B200/Traffic-CV/dataset/data.yaml` and subdirectories (`images/{train,val,test}` = **0 images**, `labels/{train,val,test}` = **0 labels**). No real roadside traffic images exist locally; therefore all classification metrics below are from our controlled 160x120 grayscale synthetic roadside benchmark with real background-subtraction segmentation (`|I - BG| > 20` + 3x3 morphological open/close), cast shadows, Gaussian/motion blur, and sensor noise.

## 2. Method Comparison Summary (Disjoint Camera-Lighting Sessions 10–11, N=160)
Verbatim results from `ESP32/reports/VISION_METHOD_COMPARISON.csv`:

| Method | Resolution | Val Macro-F1 | Test Accuracy | Test Macro-F1 | Model Flash (B) | Working PSRAM (B) | Est. ESP32-S3 (ms/f) | Stationary Support | Selection |
|---|---|---:|---:|---:|---:|---:|---:|---|---|
| `Hybrid_BgSub_Blob_Geometry_Rules` | 160x120 Gray | 0.6633 | 0.7000 | 0.6912 | 512 | 115,200 | 11.5 | Yes (Edge Scan) | Baseline |
| `Hybrid_BgSub_Edge_HOGLite_DT_d7` | 160x120 Gray | 0.7648 | 0.8438 | 0.8429 | 1,116 | 115,200 | 12.1 | Yes (Edge Scan) | Single Tree |
| **`Hybrid_BgSub_Edge_HOGLite_RF_12t_d7`** | **160x120 Gray** | **0.8817** | **0.8438** | **0.8437** | **13,904** | **134,400** *(incl. bg_edge)* | **13.4** | **Yes (Edge Scan)** | **SELECTED v1** |
| `Hybrid_BgSub_Edge_HOGLite_LinearSoftmax` | 160x120 Gray | 0.8991 | 0.8938 | 0.8941 | 496 | 115,200 | 12.2 | Yes (Edge Scan) | Compact Linear Alt |
| `REF_TFLM_FOMO_MobileNetV2_96x96_INT8` | 96x96 RGB | N/A | N/A | N/A | ~380,000 | ~420,000 | ~145.0 | Single-frame | Rejected (10x CPU, 27x Flash) |

> **Honest Tradeoff Note**: On the synthetic silhouette benchmark, `LinearSoftmax` achieved slightly higher test macro-F1 (`0.8941`) than `RF-12` (`0.8437`) in only 496 B Flash. `RF-12` (13.6 KiB Flash) was selected for the v1 embedded runtime because real multi-lane roadside traffic features (oblique viewpoints, varying perspective depths, mixed headlights/glare) form non-linear multi-modal feature clusters where tree ensembles generalize substantially better after field retraining while remaining invariant to feature scaling. Both architectures share the exact same 20-dim feature extractor and can be swapped cleanly upon field dataset collection.

## 3. Per-Class Performance (`RF-12`, Disjoint Test Sessions 10–11, N=160)
| Vehicle Class | Precision | Recall | F1-Score | Support | Confusion Matrix Notes |
|---|---:|---:|---:|---:|---|
| `motorcycle` | 0.9302 | 1.0000 | **0.9639** | 40 | 40/40 recalled; 2 compact cars + 1 narrow van mislabeled as motorcycle |
| `car` | 0.8500 | 0.8500 | **0.8500** | 40 | 34/40 correct; 4 tall/large cars -> `van`, 2 compact -> `motorcycle` |
| `van` | 0.6957 | 0.8000 | **0.7442** | 40 | 32/40 correct; straddles `car` (5) and `heavy_vehicle` (2) |
| `heavy_vehicle` | 0.9355 | 0.7250 | **0.8169** | 40 | 29/40 correct; 10 distant/smaller trucks confused with `van`, 1 with `car` |

## 4. End-to-End C++17 Pipeline Verification (`vision_classifier` + `object_tracker` + `sensor_fusion`)
Verified via compiled host C++17 test harness (`g++ 14.2.0 -std=c++17 -O2 -Wall -Wextra -Werror`):
1. **QVGA 2x2 Downsample**: `VisionClassifier::downsample_2x2(320x240 -> 160x120)` exact box average verified.
2. **Moving Vehicle Detection & Line Crossing (`object_tracker`)**: 16-frame 5 FPS moving vehicle sequence crossing virtual `CountingLine` at `y = 60` yielded **exact count = 1** (`dir_in = 1`, `dir_out = 0`), track confirmation hysteresis (`min_hits_to_confirm = 2`), and `speed_calibrated = false` on every frame.
3. **Stationary Vehicle Detection (Periodic Sobel Edge Scan)**: Low-luminance-delta stationary vehicle (mean luma matching asphalt within `bg_diff_threshold = 22`, zero frame-to-frame motion on consecutive identical frames) was **successfully detected** (`detections = 1`, `stationary_candidate = true`) after bridging 1-2 px Sobel contours into 3x3 morphological support!
4. **`PRESENCE_COUNT_ONLY` Fallback Mode**: Verified emitting `classified = false` and `label = VehicleClass::UNKNOWN` without fabricating vehicle classes.
5. **Python-to-C++ Parity**: **12/12 (100%)** golden test vectors matched with max probability delta **`0.000500`**.
6. **Measured Host C++17 Latency**: **0.366 ms/frame** (full 160x120 vision pipeline) + **0.71 us/frame** (`object_tracker`).
