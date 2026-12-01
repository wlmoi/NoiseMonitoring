# Model Card — SUARA Acoustic Event Classifier (`suara_audio_rf_v1_proto`)

## 1. Model Overview & Provenance
- **Model ID**: `suara_audio_rf_v1_proto`
- **Version**: `1.0.0-synth-proto`
- **Provenance Status**: `SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`
- **Architecture**: Native C++17 Flash-Resident Compact Random Forest (16 decision trees, max depth 8, 1,266 total nodes, 641 leaves with Q8 quantized class probability distributions)
- **Runtime Dependencies**: **Zero** (no TFLite Micro, no CMSIS-NN, no external STFT, no dynamic heap allocation)
- **Header Artifact**: `ESP32/models/audio/suara_audio_rf_model.h`
- **Training & Export Pipeline**: `ESP32/tools/training/train_audio_classifiers.py`
- **Inference Component**: `ESP32/components/audio_classifier/`

> [!WARNING]
> **Field Deployment Disclaimer**: No labeled field audio datasets (UrbanSound8K, ESC-50, FSD50K, or local roadside recordings) were present on the development workstation. All reported accuracy/F1 numbers come from a controlled, zero-leakage synthetic-physics 48 kHz waveform benchmark. Before operational field deployment, retrain on real site recordings using `train_audio_classifiers.py --dataset-dir <path>` and validate on disjoint recording sessions.

## 2. Intended Use & Hard Metrology Guardrails
- **Intended Use**: Contextual environmental sound tagging (1 Hz update rate on ESP32-S3 Core 0) to annotate continuous acoustic metrology logs and support temporal-only multimodal correlation with traffic vision.
- **Out-of-Scope / Prohibited Uses**:
  - **NEVER** modifies raw PCM samples, weighting filters, or measured `LAeq`/`LZeq`/`LCeq`/`LAF`/`LAS`/`LCpeak`.
  - **NEVER** estimates or splits per-class sound pressure levels (dBA) from classifier probabilities (`per_class_spl_estimated` is hardcoded `false`).
  - **NEVER** outputs a fabricated class when the model is unloaded (`set_model(nullptr)` -> `MODEL_NOT_INSTALLED`, `valid=false`, `predicted_class=unknown`).
  - **NEVER** serves as legal or regulatory source attribution under ISO 1996 / SNI 8427 / KEP-48/MENLH/11/1996.

## 3. Class Schema (12 Classes)
| ID | Label | Acoustic Prototype Basis |
|---:|---|---|
| 0 | `motorcycle` | 62–185 Hz RPM-modulated harmonics + mid/high exhaust noise + pass-by envelope |
| 1 | `car` | 220–3800 Hz broadband tire-road noise + mild 50–120 Hz engine harmonics |
| 2 | `heavy_vehicle` | 26–72 Hz diesel firing harmonics + strong 30–280 Hz low-bass rumble (high `LCeq-LAeq`) |
| 3 | `vehicle_horn` | Dual-tone 320–620 Hz harmonic klaxon bursts, high tonality, low flatness |
| 4 | `siren` | 500–1800 Hz FM-swept wail/yelp tones, high tonal prominence & spectral flux |
| 5 | `human_speech` | Formant-filtered glottal pulse trains with 2.2–6.5 Hz syllable modulation + fricatives |
| 6 | `construction` | High-crest-factor impulsive metallic/hammering bursts + broadband decay |
| 7 | `machinery` | Steady-state 50/60/100/120 Hz mains harmonics + fan noise, very low modulation |
| 8 | `rain` | Steady broadband high-frequency hiss (800 Hz–15 kHz) + micro-droplet ticks |
| 9 | `wind` | Sub-bass 20–180 Hz turbulent gusts, very high `LCeq-LAeq`, slow gust modulation |
| 10 | `background_noise` | Low-modulation pink/brown urban ambient noise floor |
| 11 | `unknown` | Out-of-distribution (OOD) rejection class & low-confidence abstention (`conf < 0.42`) |

## 4. Input Features (Feature Set A+B — 24 Shared Metrology Features)
Zero extra STFT/Mel/MFCC computation: reuses existing 31-band 1/3-octave levels, broadband `LAeq`/`LZeq`/`LCeq`/`LAFmax`/`LCpeak`, and shared 4096-pt Hann FFT descriptors from `dsp-core`:
- `f[0..8]`: 9 level-invariant relative macro-band averages (20–50 Hz through 10–20 kHz minus validated 63 Hz–8 kHz mean)
- `f[9..11]`: Band spectral slope (high-mid minus low-bass), peak-to-mean contrast, cross-band std dev
- `f[12..15]`: `LCeq - LAeq` (LF ratio), crest factor (`LCpeak - LCeq`), fast-envelope temporal modulation std, `LAFmax - LAeq` burstiness
- `f[16..23]`: `log10(centroid)`, `log10(bandwidth)`, `log10(rolloff85)`, spectral flatness, spectral flux, spectral entropy, tonal prominence (dB), harmonic ratio

## 5. Benchmark Performance (Synthetic-Physics Prototype Only)
- **Dataset**: 1,152 synthesized 1.0 s 48 kHz waveforms (96/class, SNR -1 to +15 dB + urban clutter), split across **12 disjoint recording sessions** (sessions 0–7 train [768], 8–9 val [192], 10–11 test [192]; zero leakage).
- **Test Metrics (Disjoint Sessions 10–11)**:
  - Raw Accuracy: **96.35%**
  - Accuracy with Confidence Rejection (`threshold = 0.42`): **93.75%**
  - Macro-F1 (12-class): **0.9404**
  - Known-11 Raw Accuracy: **96.02%**
  - Unknown/OOD Rejection Recall: **100.00%** (16/16 OOD clips rejected; 9 ambiguous low-SNR known clips safely abstained to `unknown`, only 3 hard cross-class errors out of 192 test clips)
- **Python vs C++17 Q8 Deployment Parity**: **24/24 (100%)** class match across golden test vectors, max probability delta **`0.000545`**.

## 6. Embedded Resource Footprint
- **Model Flash (`const` rodata)**: **23,268 bytes** (22.72 KiB)
- **Runtime Internal SRAM (`sizeof(AudioClassifier)`)**: **88 bytes** (+ stack scratch < 512 bytes)
- **Extra Feature Extraction Overhead**: **0.0 ms / 0 B** (100% shared SLM + FFT features)
- **Measured Host C++17 Latency (`g++ -O2`)**: **1.19 us/frame**
- **Estimated ESP32-S3 240 MHz Latency**: **~0.08 ms/frame** (< 0.8% of 10.667 ms DSP block deadline; runs asynchronously at 1 Hz on Core 0)

## 7. Known Limitations & Retraining Gate
1. Synthetic physics does not capture site-specific acoustic reflections, reverberation, wind-screen insertion loss, or real-world co-occurring multi-source mixtures.
2. INMP441 MEMS microphone roll-off below 60 Hz and above 15 kHz attenuates extreme sub-bass (`wind`, `heavy_vehicle`) and ultrasonic rain energy compared to ideal flat synthetic spectra; retraining MUST use recordings captured through the actual deployed INMP441 enclosure.
3. Field promotion from `SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED` to `FIELD_VALIDATED` requires >= 500 real labeled clips per target class across >= 5 disjoint site/weather sessions and verification of macro-F1 >= 0.80 and OOD rejection >= 0.75.
