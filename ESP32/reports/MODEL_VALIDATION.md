# SUARA Edge AI & Computer Vision Model Validation Report

## 1. Validation Status Matrix (Honest Evidence Taxonomy)
| Subsystem | Model ID | Software Implemented | Host C++17 Compiled (`-Werror`) | Python-to-C++ Parity Verified | Synthetic Prototype Benchmarked | Real Field Dataset Validated | Hardware Bench Tested (ESP32-S3) |
|---|---|---|---|---|---|---|---|
| Acoustic Classifier | `suara_audio_rf_v1_proto` | YES | YES (`g++ 14.2.0`) | YES (`24/24`, max err `0.000545`) | YES (1,152 clips, 12 sessions) | **NO (`SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`)** | **PENDING** |
| Vision Classifier | `suara_vision_rf_v1_proto` | YES | YES (`g++ 14.2.0`) | YES (`12/12`, max err `0.000500`) | YES (960 frames, 12 sessions) | **NO (`SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`)** | **PENDING** |
| Object Tracker | `ObjectTracker` (IoU + Kalman-lite) | YES | YES (`g++ 14.2.0`) | N/A (deterministic C++) | YES (16-frame crossing + hysteresis) | **PENDING** | **PENDING** |
| Sensor Fusion | `SensorFusion` (Temporal Sync) | YES | YES (`g++ 14.2.0`) | N/A (deterministic C++) | YES (4 association scenarios) | **PENDING** | **PENDING** |

## 2. Zero-Leakage Protocol Verification
Both training pipelines (`ESP32/tools/training/train_audio_classifiers.py` and `ESP32/tools/training/train_vision_classifier.py`) enforce strict **group-level splitting**:
- **Audio**: 12 disjoint synthetic recording sessions (each with distinct ambient noise spectral slope, pitch/RPM bias, and microphone gain offset) partitioned strictly as `sessions 0..7` (Train, 66.7%), `sessions 8..9` (Val, 16.7%), `sessions 10..11` (Test, 16.7%). Real dataset ingestion supports official UrbanSound8K fold splits and filename session-prefix grouping.
- **Vision**: 12 disjoint camera-lighting/scale sessions partitioned identically (`0..7` Train, `8..9` Val, `10..11` Test).

## 3. Python-to-C++ Quantized Deployment Parity Verification
To verify that Q8 leaf probability quantization (`uint8_t` in `[0..255]`) and C++17 tree traversal faithfully match the Python float64 reference:
- **Audio (`suara_audio_rf_model.h`)**: Tested on 24 golden test vectors (2 per class from disjoint test sessions 10–11) -> **`24/24` exact predicted-class match**, maximum class probability discrepancy **`0.000545`** (well below `1/255 = 0.00392`).
- **Vision (`suara_vision_rf_model.h`)**: Tested on 12 golden test vectors (3 per class from disjoint test sessions 10–11) -> **`12/12` exact predicted-class match**, maximum class probability discrepancy **`0.000500`**.

## 4. Guardrail & Failure-Mode Verification Results (C++17)
| Guardrail / Failure Mode | Test Condition | Verified Behavior | Result |
|---|---|---|---|
| `MODEL_NOT_INSTALLED` (Audio) | `ac.set_model(nullptr)` | `valid=false`, `model_status=MODEL_NOT_INSTALLED`, `predicted_class=UNKNOWN` | **PASS** |
| Invalid Metrology Input (Audio) | `input.valid = false` | `valid=false`, `predicted_class=UNKNOWN`, `quality_flags` preserved | **PASS** |
| No Per-Class SPL Fabrication | All audio calls | `per_class_spl_estimated == false` invariant asserted | **PASS** |
| Stationary Vehicle Detection | Low-luma-delta vehicle, 0 inter-frame motion | Edge scan fires (`edge_scan_executed=true`), `detections=1`, `stationary_candidate=true` | **PASS** |
| `PRESENCE_COUNT_ONLY` Mode | Mode switched dynamically | Detections emitted with `classified=false`, `label=UNKNOWN` | **PASS** |
| No Uncalibrated Speed Claims | 16-frame moving track | `speed_calibrated == false` invariant asserted on output & tracks | **PASS** |
| Temporal-Only Fusion | Single vehicle + matched acoustic peak | `association_type = TEMPORAL_CORRELATION_ONLY`, verbatim SPLs preserved, `spatial_localization_supported=false`, `per_source_spl_estimated=false` | **PASS** |
| Overlapping Sources Flagging | Ambiguous acoustics or >=2 simultaneous vehicles | `association_type = UNRESOLVED_OVERLAPPING_SOURCES`, `overlapping_sources_detected=true` | **PASS** |
| Camera-Offline Resilience | Audio event outside visual window | `association_type = ACOUSTIC_ONLY`, metrology unaffected | **PASS** |

## 5. Mandatory Criteria to Promote Models to `FIELD_VALIDATED`
1. Collect >= 500 labeled clips per audio class through the physical INMP441 enclosure across >= 5 disjoint days/locations; retrain via `train_audio_classifiers.py --dataset-dir <path>` and confirm disjoint-session macro-F1 >= 0.80 and OOD rejection >= 0.75.
2. Collect >= 300 labeled roadside frames per vehicle class from the mounted OV5640 camera across daytime/overcast/shadow conditions; retrain via `train_vision_classifier.py --dataset-dir <path>` and confirm 4-class macro-F1 >= 0.80 and virtual counting line error <= 10%.
3. Measure actual ESP32-S3 on-target execution times via `esp_timer_get_time()` and confirm zero audio DMA overruns over a 24-hour burn-in.
