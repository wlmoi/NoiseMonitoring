# Acoustic Design Review — SUARA ESP32-S3 Precision Instrument

> **Design Classification**: **IEC 61672 Class 1 Design Target** (Digital Architecture & Signal Processing)  
> **Certification Status**: **NOT IEC 61672 Class 1 Certified** | **IEC 61010-1 / 60529 / 61326-1 / 60068: NOT VERIFIED**

## 1. Executive Summary
This design review evaluates SUARA's transition from a two-board ESP32-S3 + Raspberry Pi prototype (`New_Software.zip`) to a standalone ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100) + INMP441 + OV5640 instrument. It separates **what software and digital signal processing can mathematically guarantee** (Category A) from **what requires physical bench calibration** (Category B) and **what requires accredited electroacoustic/EMC laboratory conformity assessment** (Category C).

## 2. Design Goals vs Physical Reality Matrix

| Subsystem | Design Target | Achievable on ESP-0100 + INMP441 | Hard Physical / Verification Limit |
| :--- | :--- | :--- | :--- |
| **Digital PCM Scaling** | Zero peak-vs-RMS error ($\pm 0.01\text{ dB}$) | **Yes (Category A)** | Verified mathematically (`FS_rms = 2^23 / sqrt(2)`). |
| **Broadband A, C, Z Weighting** | IEC 61672-1 Class 1 digital curve ($\le 0.15\text{ dB}$ 20 Hz–12.5 kHz) | **Yes (Category A)** | Digital filters match analytical pole-zero response; acoustic capsule response still bounds real-world response. |
| **Fast (125 ms) / Slow (1 s) & $L_{\text{eq}}$** | Double-precision continuous integration, zero reset | **Yes (Category A)** | Verified against analytical tone-bursts & steady tones. |
| **31-Band 1/3-Octave (20 Hz–20 kHz)** | IEC 61260-1 base-10 continuous multirate bank | **Digital: all 31 bands; Acoustic: 63 Hz–8 kHz target** | INMP441 $-3\text{ dB}$ acoustic response is $60\text{ Hz}$–$15\text{ kHz}$; bands $< 63\text{ Hz}$ and $> 8\text{ kHz}$ marked extended/unvalidated. |
| **Linear Dynamic Range** | Low self-noise, high overload headroom | **$\approx 43\text{ dBA}$ to $\approx 115\text{ dB SPL}$ linear target** | INMP441 EIN $\approx 33\text{ dBA}$ ($61\text{ dBA}$ SNR) and AOP $\approx 120\text{ dB SPL}$ prevent Class 1 low-noise ($< 25\text{ dBA}$) or extreme impulse ($> 130\text{ dB}$) claims. |
| **Field Calibration Accuracy** | Guard-banded $|\text{error}| + U \le 3.0\text{ dB}$ | **Yes, within tested range (Category B)** | Requires Mode B/C calibration with traceable IEC 60942 calibrator / Class 1 reference SLM and independent holdout validation. |
| **Formal IEC Class 1 Type Approval** | IEC 61672-1/-2, IEC 61260-1/-2 | **No (Category C — Not Achieved)** | Requires IEC 61094 WS/LS condenser transducer, licensed standard tables (`STANDARD_TEXT_REQUIRED`), and accredited lab testing. |
| **Safety, IP, EMC, Environmental** | IEC 61010-1, 60529, 61326-1, 60068 | **`NOT_VERIFIED`** | Unsealed prototype enclosure + co-located Wi-Fi/OV5640; no lab qualification conducted. |

## 3. INMP441 Electroacoustic Limitation Assessment
The INMP441 digital MEMS microphone provides clean 24-bit I2S output without an external analog preamp/ADC, making it attractive for compact IoT instruments, but its physical specifications MUST be transparently enforced in firmware and documentation:

1. **Nominal Sensitivity**: $-26\text{ dBFS}$ ($\pm 3\text{ dB}$ manufacturing tolerance!) at $94\text{ dB SPL}$ ($1\text{ kHz}$). A $\pm 3\text{ dB}$ unit-to-unit spread means an uncalibrated Mode A unit can easily exhibit multi-dB error out of the box—hence the mandatory `FACTORY_ESTIMATE` and `UNCALIBRATED` warning badges.
2. **Noise Floor**: $61\text{ dBA}$ SNR referenced to $94\text{ dB SPL}$ yields $\approx 33\text{ dBA}$ Equivalent Input Noise (EIN). Measurements below $\approx 43\text{ dBA}$ suffer $> 0.4\text{ dB}$ self-noise contamination and trigger `BELOW_VALIDATED_RANGE`.
3. **Frequency Response**: Datasheet $-3\text{ dB}$ acoustic limits are $60\text{ Hz}$ to $15\text{ kHz}$, with a natural Helmholtz high-frequency resonance peak near $10\text{–}15\text{ kHz}$ depending on the breakout PCB port geometry.
4. **Counterfeit & Breakout Board Risk**: Low-cost INMP441 breakouts frequently exhibit unsealed solder ports, missing 100 kΩ SD pull-down resistors, poor VDD decoupling, or non-genuine silicon with degraded SNR or inverted L/R timing. Every physical board must pass the I2S integrity audit in `HARDWARE_BRINGUP.md` before calibration.
5. **Acoustic Coupling Risk**: Because the INMP441 is a flat bottom-port (or top-port-routed PCB) module rather than a $1/2\text{-inch}$ cylindrical cartridge, mating it to an IEC 60942 calibrator requires a custom rigid sealed adapter whose cavity volume error must be characterized and included in the GUM Type B uncertainty budget.

## 4. Historical B500 Measurements — Proper Scientific Interpretation
Prior project documentation (B500 Section 2.3.1, audited in `ESP32/legacy_reference/New_Software/docs/CALIBRATION_AND_SOUNDSCAPE.md`) recorded three white-noise comparison trials against a reference SLM:
- **Z-weighted errors**: $+1.2\text{ dB}$, $+1.4\text{ dB}$, $+1.1\text{ dB}$
- **A-weighted errors**: $+3.55\text{ dB}$, $+3.77\text{ dB}$, $+3.35\text{ dB}$ (note: the original B500 table header mislabeled the column `LZeq` despite its `LAeq` caption and dBA units)

**Design Decision**: These numbers are preserved strictly as **historical diagnostic evidence** proving that the legacy chain had spectrum-dependent bias (arising from the combined effects of the missing $+3.0103\text{ dB}$ RMS offset, legacy NVS gain `2.3125`, fixed INMP441 EQ, band-summed weighting, and unit-specific capsule response). **They are NEVER hardcoded as universal correction constants.** Every SUARA ESP32-S3 unit must undergo its own Mode B/C calibration and independent validation.

## 5. Multimodal Isolation & Edge AI Metrology Safeguards
Co-locating an OV5640 camera, Wi-Fi radio, and native Edge AI classifiers on the same ESP32-S3 introduces two risks that the architecture explicitly mitigates:
1. **CPU / DMA Starvation**: Core 1 is dedicated exclusively to I2S DMA + acoustic DSP; Core 0 hosts Wi-Fi, HTTP/WS, camera, and AI, supervised by the 5-state Resource Governor.
2. **Metrological Contamination**: Neither `audio_classifier`, `vision_classifier`, nor `sensor_fusion` can mutate raw PCM samples, filter states, or SPL values. Acoustic classifiers NEVER fabricate per-class dBA contributions from softmax probabilities; visual-acoustic pairing is explicitly tagged `TEMPORAL_CORRELATION_ONLY` (no single-microphone spatial localization claim), and overlapping sound events are tagged `UNRESOLVED_OVERLAPPING_SOURCES`.

## 6. Sign-Off Conditions for Deployment
Before deploying any SUARA unit for field environmental surveys:
1. Pass all Category A digital verification tests (`verifier` report).
2. Complete physical pin continuity, power-rail ripple, and Wi-Fi/camera coexistence noise-floor bench tests (`BENCH_VERIFICATION_PROTOCOL.md`).
3. Execute Mode B + Mode C calibration with an unexpired reference instrument and pass independent holdout guard-band validation ($|\text{error}| + U \le 3.0\text{ dB}$).
4. Retain transparent reporting of `QualityFlags`, `CalibrationProfile` scope, and non-certified status in all exported reports.
