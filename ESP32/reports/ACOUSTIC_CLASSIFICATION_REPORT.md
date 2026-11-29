# SUARA Acoustic Classification Verification & Evaluation Report

## 1. Provenance & Scientific Honesty Statement
- **Model Evaluated**: `suara_audio_rf_v1_proto` (`RandomForest_16t_d8_Q8Leaf`, `ESP32/models/audio/suara_audio_rf_model.h`)
- **Provenance Tag**: `SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`
- **Verification Scope**:
  - **Python Synthetic-Physics Benchmark**: Executed (`train_audio_classifiers.py --clips-per-class 96 --seed 42`, 1,152 48 kHz clips across 12 disjoint recording sessions).
  - **Native C++17 Component Compilation & Execution**: Executed (`g++ 14.2.0 -std=c++17 -O2 -Wall -Wextra -Werror`, zero warnings).
  - **Python-to-C++ Numerical Parity**: Executed (24/24 golden vectors matched, max prob delta `0.000545`).
  - **Real Outdoor / Public Dataset (UrbanSound8K/ESC-50) Validation**: **NOT YET PERFORMED** (no local audio dataset present on host; ingestion CLI implemented and ready).

## 2. Disjoint-Session Test Results (Synthetic Prototype, N=192)
- **Raw 12-Class Accuracy**: **96.35%**
- **Accuracy with Low-Confidence Rejection (`threshold = 0.42`)**: **93.75%**
- **12-Class Macro-F1**: **0.9404**
- **Known-11 Raw Accuracy**: **96.02%**
- **Unknown / OOD Rejection Recall**: **100.00%** (16/16 OOD clips rejected)

### Per-Class Performance Breakdown (With Confidence Rejection Active)
| Class | Precision | Recall | F1-Score | Support | Error Analysis |
|---|---:|---:|---:|---:|---|
| `motorcycle` | 1.0000 | 0.7500 | 0.8571 | 16 | 3 low-SNR clips safely abstained to `unknown`; 1 confused with `vehicle_horn` |
| `car` | 0.9375 | 0.9375 | 0.9375 | 16 | 1 steady low-SNR clip confused with `machinery` |
| `heavy_vehicle` | 1.0000 | 0.9375 | 0.9677 | 16 | 1 low-SNR clip abstained to `unknown` |
| `vehicle_horn` | 0.9333 | 0.8750 | 0.9032 | 16 | 1 confused with `car`, 1 abstained to `unknown` |
| `siren` | 1.0000 | 0.9375 | 0.9677 | 16 | 1 abstained to `unknown` |
| `human_speech` | 1.0000 | 1.0000 | 1.0000 | 16 | Zero errors on synthetic speech |
| `construction` | 1.0000 | 1.0000 | 1.0000 | 16 | High crest factor separates impulses cleanly |
| `machinery` | 0.9333 | 0.8750 | 0.9032 | 16 | 2 abstained to `unknown` |
| `rain` | 1.0000 | 1.0000 | 1.0000 | 16 | High-frequency brilliance + flatness separates cleanly |
| `wind` | 1.0000 | 0.9375 | 0.9677 | 16 | 1 abstained to `unknown` |
| `background_noise` | 1.0000 | 1.0000 | 1.0000 | 16 | Low modulation + pink slope separates cleanly |
| `unknown` (OOD/Abstain) | 0.6400 | 1.0000 | 0.7805 | 16 | All 16 OOD clips caught; precision 0.64 reflects 9 conservative abstentions |

> **Key Takeaway**: Out of 192 disjoint-session test clips, only **3 hard cross-class misclassifications** occurred (1.56%); the remaining 9 errors were conservative low-confidence abstentions to `unknown`, which is the desired fail-safe behavior for an engineering measurement instrument.

## 3. Runtime Safety, Post-Processing & Guardrail Verification (C++17 Unit Tests)
Verified in compiled native C++17 execution (`verify_edge_ai.cpp`):
1. **`MODEL_NOT_INSTALLED` Handling**: Calling `ac.set_model(nullptr)` returns `valid = false`, `model_status = AudioModelStatus::MODEL_NOT_INSTALLED`, `predicted_class = AudioClass::UNKNOWN`, `low_confidence = true`, without crashing or emitting fabricated labels.
2. **Invalid Metrology Rejection**: Passing `input.valid = false` or insufficient valid 1/3-octave bands returns `valid = false` and passes through `quality_flags_passthrough` verbatim.
3. **Temporal Smoothing & Multilabel/Ambiguity Flags**: Exponential probability smoothing (`alpha = 0.35`), `top3[3]` ranked output, `active_classes_mask` (classes >= `0.25`), and `ambiguous` flag (`top1 - top2 < 0.12` or >=2 active known classes) verified.
4. **Metrology Isolation**: `per_class_spl_estimated` is strictly `false` on every code path; classifier accepts `const AudioFeatureInput&` and cannot mutate audio samples or SPL accumulators.
5. **Diagnostic Rule Backend**: `AudioClassifierBackend::RULE_BASED_DIAGNOSTIC` verified runnable on demand for A/B diagnostics.
