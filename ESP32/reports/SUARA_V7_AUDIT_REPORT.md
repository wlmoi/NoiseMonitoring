# SUARA V7 — Multidisciplinary Engineering Audit Report (ESP32-S3)

> **Audit Scope**: Folder `ESP32/` — Target **ESP32-S3-WROOM-1-N16R8 CAM (SKU ESP-0100)**  
> **Machine-Readable Audit CSV**: [`SUARA_V7_AUDIT_REPORT.csv`](SUARA_V7_AUDIT_REPORT.csv)

---

## 1. Executive Audit Verdict

| Audit Area | Auditor Role | Status | Key Evidence |
| :--- | :--- | :---: | :--- |
| **Hardware Pinout & Memory Map** | Embedded Systems Engineer | **PASS** | 0 GPIO conflicts verified by `static_assert` in `board_config.h` & `pin_config.h`; Flash (`26–32`) & Octal PSRAM (`33–37`) protected; [`pinplanning.md`](../pinplanning.md) & [`GPIO_CONFLICT_MATRIX.csv`](../docs/GPIO_CONFLICT_MATRIX.csv) 100% synced. |
| **ESP-IDF v5.3.2 Build Readiness** | Firmware Integration Engineer | **PASS** | `idf.py build` succeeded with **0 errors**; `suara_esp32s3.bin` = **1,805,072 B** (56.9% of 4 MiB `ota_0` free); all verification scripts in `test.ps1` passed. |
| **Arduino IDE Build Readiness** | Firmware Integration Engineer | **PASS** | `SUARA_ESP32S3_V7.ino` compiled with **0 errors** on `esp32:esp32 3.3.12` (16 MiB QIO, OPI PSRAM, 9.9 MiB FS); Flash **34%**, DRAM **19%**, zero external libraries required. |
| **Independent Acoustic Metrology** | Acoustic Consultant | **PASS (Digital)** | 48 kHz PCM24 → DC blocker → single calibration gain → IEC 61672-1 A/C/Z SOS biquads (max error **0.0064 dB A / 0.0022 dB C**); strictly isolated from AI (no AI denoising or AGC). Physical Class 1 conformity requires accredited calibrator bench test. |
| **Single-Model `SUARA-AVNet-Tiny V7`** | TinyML & CV Engineer | **PASS (Graph & Parity)** | Exact single-graph architecture in [`suara_avnet_v7.py`](../tools/training/suara_avnet_v7.py): vision **374,976 MACs**, audio **1,164,096 MACs**, total **1,762,248 MACs**, **1,893 params**, ~128 KiB INT8 arena. TensorFlow is not installed on this host, so INT8 `.tflite` export awaits GPU/TF training run. |
| **Frequency Grouping & Consistency** | DSP Engineer | **PASS** | Exact `1025 → 129 → 1025` bin mapping (`0..63` indiv, `64×15`, `1024` indiv) verified in Python & C++; softmax mixture consistency error = **9.16 × 10⁻¹⁶**. |
| **≥ 15 FPS Real-Time Target** | Real-Time Systems Engineer | **PROVISIONAL** | 1.76M total MACs is analytically feasible at ≥15 FPS on ESP32-S3 240 MHz with ESP-NN PIE SIMD; sustained hardware FPS with OV5640 + trained INT8 `.tflite` MUST be benchmarked on physical board before claiming production FPS. |
| **31-Day Local Storage & Sync** | Embedded Storage Engineer | **PASS** | 96 B CRC32 record × 44,640 (31 days @ 1-min) = **4.09 MiB** — fits with large margin in 7 MiB ESP-IDF `storage` and 9.9 MiB Arduino LittleFS; monotonic `seq` + NVS cursor prevents sync duplication. |

---

## 2. Scientific References Audit (Adopted / Modified / Must Be Verified)

> **Verification Notice**: None of the references below establish the performance of SUARA; all accuracy, separation, latency, and metrology claims must be measured on SUARA's own hardware and field datasets.

| Reference | What Is Adopted | What Is Modified | What Must Be Verified |
| :--- | :--- | :--- | :--- |
| **Sandler et al., MobileNetV2 (CVPR 2018)** | Depthwise separable convolutions for low-MAC visual feature extraction. | Reduced to a 5-layer micro encoder (`8→12→16→16→5` ch, 374,976 MACs) instead of full inverted-residual MobileNetV2. | Visual classification recall on distant/occluded vehicles and `truck` vs `heavy_vehicle` separation. |
| **Edge Impulse, FOMO (2022)** | Centroid-based `12×12` grid heatmap detection (`[1, 12, 12, 5]`) avoiding heavy anchor/NMS overhead. | Integrated as Head 1 of a multimodal single graph sharing features with audio fusion. | Centroid collisions for side-by-side motorcycles and multi-lane traffic counting accuracy. |
| **Zhang et al., Hello Edge (2017)** | Depthwise separable CNN (DS-CNN) on 2D time-frequency spectrograms for MCU audio classification. | Extended to `[1, 24, 129, 1]` grouped STFT features shared between classification and spectral masking. | Whether 24-frame (~0.26 s) context is sufficient or needs ~1 s temporal context inside the same model. |
| **Zhao et al., The Sound of Pixels (ECCV 2018)** | Visual-conditioned spectral mask estimation for audio source separation. | Replaced heavy U-Net/ResNet with lightweight `1×1` mask head + additive `visual_valid`-gated soft prior. | Per-class separation SDR/SI-SDR and reconstructed LAeq error when muting a vehicle class. |
| **Owens & Efros (ECCV 2018)** | Audio-visual scene correspondence for cross-modal cueing. | Enforced soft-prior constraint: missing/off-screen visual evidence never suppresses acoustic detection. | False-suppression rate under camera occlusion, night/glare, and off-screen sirens/trucks. |
| **Caruana, Multitask Learning (1997)** | Shared representation across detection, acoustic classification, and spectral masking. | Three-head single INT8 graph with fixed-shape outputs. | Negative transfer evaluation vs single-task baselines on validation split. |
| **Wisdom et al. (ICASSP 2019)** | Mixture consistency constraint ($\sum_k \hat{S}_k = X$). | Enforced structurally via 6-class softmax across spectral masks (`motorcycle, car, truck, heavy_vehicle, background, unknown_residual`). | Energy conservation of reconstructed broadband LAeq against original calibrated LAeq. |
| **FHWA Noise Measurement Handbook** | Pass-by measurement protocol, SEL for isolated vehicle events, instrumentation hygiene. | Adapted to autonomous 24/7 roadside ESP32-S3 node with INMP441 MEMS sensor. | Field validation against a calibrated Class 1 reference sound level meter (target ≤ 3 dBA error, 45–110 dBA). |

---

## 3. Implementation References & License Audit

| Library / Component | Source | License | Usage in SUARA ESP32-S3 |
| :--- | :--- | :--- | :--- |
| **ESP-IDF v5.3.2** | `espressif/esp-idf` | Apache-2.0 | Core RTOS, I2S DMA, SPIFFS/LittleFS, NVS, Wi-Fi, HTTP/WS, OTA |
| **ESP32-Camera (`^2.0.14`)** | `espressif/esp32-camera` | Apache-2.0 | OV5640 DVP driver with Octal PSRAM DMA frame buffers |
| **ESP-DSP (`^1.5.0`)** | `espressif/esp-dsp` | Apache-2.0 | ESP32-S3 PIE SIMD FFT & biquad acceleration |
| **ESP-NN / ESP-TFLite-Micro** | `espressif/esp-nn`, `esp-tflite-micro` | Apache-2.0 | INT8 single-model inference runtime target for `SUARA-AVNet-Tiny V7` |
| **ESP-MQTT** | `espressif/esp-mqtt` | Apache-2.0 | Legacy + Schema-V2 telemetry with QoS 1 & TLS/WS |
| **LittleFS** | `littlefs-project/littlefs` | BSD-3-Clause | Power-loss-resilient 31-day local storage (Arduino IDE & ESP-IDF option) |
| **INA219** | Texas Instruments | Hardware IC (register-level I2C) | Optional bus voltage, current, and power measurement on Aux I2C (`0x40`) |

---

## 4. Complete CSV File Directory in `ESP32/`

| CSV File | Absolute Path | Purpose |
| :--- | :--- | :--- |
| **V7 Master Audit CSV** | `D:\NoiseMonitoring\NoiseMonitoring\ESP32\reports\SUARA_V7_AUDIT_REPORT.csv` | Structured pass/provisional audit of all V7 domains |
| **GPIO Conflict Matrix** | `D:\NoiseMonitoring\NoiseMonitoring\ESP32\docs\GPIO_CONFLICT_MATRIX.csv` | Complete GPIO 0–48 conflict & strapping verification table |
| **16 MiB Partition Table** | `D:\NoiseMonitoring\NoiseMonitoring\ESP32\partitions.csv` | ESP-IDF 16 MiB Flash partition layout (`ota_0`, `ota_1`, `storage`, `models`) |
| **Requirements Traceability** | `D:\NoiseMonitoring\NoiseMonitoring\ESP32\requirements\traceability_matrix.csv` | Requirements-to-component-to-test traceability |
| **Standards Traceability** | `D:\NoiseMonitoring\NoiseMonitoring\ESP32\reports\STANDARDS_TRACEABILITY.csv` | IEC 61672 / IEC 61260 / ISO 1996 / SNI 8427 mapping |
| **Octave 31-Band Verification** | `D:\NoiseMonitoring\NoiseMonitoring\ESP32\reports\OCTAVE_31_BAND_VERIFICATION.csv` | 1/3-octave digital filter verification results |
| **Memory & CPU Budgets** | `D:\NoiseMonitoring\NoiseMonitoring\ESP32\reports\MEMORY_BUDGET.csv`, `COMPONENT_MEMORY.csv`, `CPU_EXECUTION_BUDGET.csv`, `RESOURCE_BUDGET.csv` | Linker-verified SRAM, Flash, PSRAM, and CPU load budgets |
| **Uncertainty & Calibration** | `D:\NoiseMonitoring\NoiseMonitoring\ESP32\reports\MEASUREMENT_UNCERTAINTY.csv`, `UNCERTAINTY_BUDGET.csv` | Metrological uncertainty budget |
| **Golden Reference & Filters** | `D:\NoiseMonitoring\NoiseMonitoring\ESP32\tools\golden_reference\golden_reference_results.csv`, `ESP32\tools\coefficient_generation\filter_verification_table.csv` | Analytical golden reference and biquad filter verification |
| **On-Device Live Measurement CSV** | `http://192.168.4.1/api/history.csv` *(or Serial command `csv`)* | Live downloadable CSV of 31-day local measurements from ESP32-S3 |
