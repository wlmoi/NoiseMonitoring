# SUARA Acoustic Feature Selection Report

## 1. Objective
Determine the minimum-cost, highest-utility acoustic feature representation for ESP32-S3 on-device classification while **eliminating duplicate DSP work** (reusing features already computed by SUARA's mandatory 48 kHz IEC 61672 / IEC 61260 / 4096-pt FFT metrology pipeline).

## 2. Candidate Feature Sets Evaluated
All four feature sets were extracted from the exact same 1,152 synthesized 48 kHz waveforms (96/class x 12 classes, SNR -1..+15 dB, 12 disjoint recording sessions) inside `ESP32/tools/training/train_audio_classifiers.py`:

| Feature Set | Dim | Description | Extra DSP Required on ESP32-S3 | Extra CPU (ms) | Extra Scratch SRAM (B) |
|---|---:|---|---|---:|---:|
| **Set A (SLM-only)** | 16 | 9 relative 1/3-octave macro-bands (20 Hz–20 kHz), band slope, peak-to-mean contrast, band std, `LCeq-LAeq`, crest factor, temporal modulation std, `LAFmax-LAeq` | None (reuses `octave_analyzer` + `weighting_filters` + `time_weighting`) | 0.0 | 0 |
| **Set B (FFT-only)** | 9 | `log10(centroid)`, `log10(bandwidth)`, `log10(rolloff85)`, flatness, flux, entropy, tonal prominence, harmonic ratio, `log10(dominant_freq)` | None (reuses `fft_analyzer`) | 0.0 | 0 |
| **Set A+B (Shared SLM+FFT)** | **24** | Union of Set A (16) + Set B (8 core FFT descriptors) — **exact 1:1 match to C++ `AudioClassifier::extract_features()`** | **None (100% shared metrology pipeline)** | **0.0** | **0** |
| **Set C (Compact MFCC)** | 26 | 13 MFCC frame means + 13 MFCC frame stds from 26-band Mel filterbank + DCT | **Duplicate STFT + Mel matrix + DCT** | **~2.4** | **~18,432** |

## 3. Quantitative Ablation Across Models (Disjoint Test Sessions 10–11, N=192)
Verbatim results from `ESP32/reports/CLASSIFIER_COMPARISON.csv`:

| Feature Set | DecisionTree d8 Macro-F1 | RandomForest 16t Macro-F1 | RF-16 Known-11 Acc | RF-16 OOD Reject | Logistic L2 Macro-F1 | CompactMLP INT8 Macro-F1 | Extra ESP32-S3 Cost |
|---|---:|---:|---:|---:|---:|---:|---|
| `Set_A_SLM_16` | 0.8424 | 0.9249 | 0.9489 | 1.0000 | 0.9793 | 0.9896 | 0.0 ms / 0 B |
| `Set_B_FFT_9` | 0.7954 | 0.8345 | 0.8636 | 1.0000 | 0.8030 | 0.9057 | 0.0 ms / 0 B |
| **`Set_AB_Shared_SLM_FFT_24`** | **0.8529** | **0.9404** | **0.9602** | **1.0000** | **0.9948** | **0.9843** | **0.0 ms / 0 B (SELECTED)** |
| `Set_C_MFCC_26` | 0.8981 | 0.9540 | 0.9830 | 0.9375 | 0.9791 | 0.9896 | +2.4 ms / +18.4 KiB |

## 4. Key Engineering Findings
1. **FFT descriptors alone (`Set_B_FFT_9`) are insufficient**: Macro-F1 drops to `0.8345` (RF-16) and `0.8030` (Linear) because aggregate spectral moments cannot resolve multi-octave energy distribution (e.g., sub-bass wind vs diesel heavy vehicles vs broadband rain).
2. **SLM 1/3-octave + broadband temporal features (`Set_A_SLM_16`) carry most of the discriminative power**: RF-16 jumps +0.0904 F1 (`0.8345` -> `0.9249`) purely from level-invariant relative 1/3-octave macro-bands, `LCeq - LAeq`, crest factor, and fast-envelope modulation.
3. **Combining shared SLM + shared FFT (`Set_AB_Shared_SLM_FFT_24`) yields the Pareto optimum**:
   - Adds +0.0155 macro-F1 over SLM-only (`0.9249` -> `0.9404` on RF-16; `0.9793` -> `0.9948` on Logistic) by adding tonal prominence, harmonic ratio, flatness, and spectral flux (crucial for distinguishing `siren`, `vehicle_horn`, and `machinery` from broadband traffic).
   - Achieves **100.0% OOD/unknown rejection** on RF-16 while adding **0.0 ms CPU** and **0 bytes scratch RAM** beyond existing metrology!
4. **MFCC (`Set_C_MFCC_26`) does not justify its duplicate DSP overhead**: Compared to `Set_AB_Shared_SLM_FFT_24`, MFCC adds only `+0.0136` RF-16 F1 while *reducing* RF-16 OOD rejection (`1.0000` -> `0.9375`), *reducing* Logistic F1 (`0.9948` -> `0.9791`), and requiring +2.4 ms extra CPU and +18.4 KiB extra SRAM for a redundant Mel-DCT transform.

## 5. Level-Invariance & Metrology Decoupling Guarantee
All 9 macro-band features (`f[0..8]`) subtract the mean validated 63 Hz–8 kHz level (`core_mean`), and `f[9..15]` use purely relative dB differences (`hi_mid - lo_bass`, `LCeq - LAeq`, `LCpeak - LCeq`, `LAFmax - LAeq`, envelope std). Consequently, absolute SPL gain shifts (e.g., Mode A factory estimate vs Mode B calibrated sensitivity) do not bias classification, and the feature extractor is strictly read-only with respect to metrology.
