# IEC 61672 Class 1 Design Target Review

> **Status**: **IEC 61672 Class 1 Design Target (Digital Processing Architecture Only — NOT IEC Class 1 Certified)**  
> **Normative Clause & Table Notice**: Full licensed copies of IEC 61672-1, IEC 61672-2, and IEC 61672-3 are not bundled in this repository. Exact official clause numbers and full legal tolerance tables are marked `STANDARD_TEXT_REQUIRED` and must be verified against official IEC publications before any formal conformity assessment.

## 1. Scope & Engineering Honesty
SUARA's ESP32-S3 firmware is engineered so that its **digital signal processing (DSP) pipeline**—sampling, scaling, A/C/Z frequency weighting, Fast/Slow exponential time weighting, double-precision $L_{\text{eq}}$ energy integration, and $L_{\text{Cpeak}}$ detection—is designed toward IEC 61672-1 Class 1 mathematical accuracy.

However, a sound level meter's IEC 61672 Class 1 conformity is an **electroacoustic, mechanical, environmental, and EMC property of the complete physical instrument**, never of software alone.

## 2. Three-Part Standard Breakdown

| Standard | Role in SUARA | Current Verification Status | Remaining Requirements |
| :--- | :--- | :--- | :--- |
| **IEC 61672-1** (`STANDARD_TEXT_REQUIRED`) | Target mathematical specifications for frequency weightings (A, C, Z), time weightings (F = 125 ms, S = 1 s), $L_{\text{eq}}$, $L_{\text{Cpeak}}$, overload/under-range flagging. | **Digital Design Target Verified (Category A)** via analytical pole-zero and synthetic test-signal verification. | Full licensed tolerance-table check (`STANDARD_TEXT_REQUIRED`) + electroacoustic transducer qualification. |
| **IEC 61672-2** (`STANDARD_TEXT_REQUIRED`) | Pattern evaluation (type approval): free-field directional response, acoustic tonebursts, level linearity, self-noise, climatic & RF immunity. | **NOT VERIFIED** | Accredited electroacoustic + EMC laboratory pattern evaluation; measurement-grade capsule required for legal Class 1. |
| **IEC 61672-3** (`STANDARD_TEXT_REQUIRED`) | Periodic testing: electrical injection checks, 1 kHz acoustic calibrator checks, weighting & linearity verification. | **Digital Self-Test Implemented** (`DIGITAL_SELF_TEST`); physical periodic test workflow documented. | Calibrated acoustic coupler, traceable IEC 60942 Class 1 calibrator, and physical test bench. |

## 3. INMP441 Hardware Limitations Preventing Unqualified Class 1 Claims
Even with a mathematically exact DSP chain, the **InvenSense/TDK INMP441** omnidirectional digital I2S MEMS microphone imposes hard physical constraints:

1. **Self-Noise / Dynamic Floor**: Nominal sensitivity $-26\text{ dBFS}$ at $94\text{ dB SPL}$ ($1\text{ kHz}$) and nominal $61\text{ dBA}$ SNR imply an **Equivalent Input Noise (EIN) of $\approx 33\text{ dBA}$**. Quiet environments below $\approx 43\text{ dBA}$ (where SNR drops below $10\text{ dB}$) cannot meet Class 1 low-level linearity or self-noise expectations.
2. **Acoustic Bandwidth**: Datasheet $-3\text{ dB}$ acoustic response is **$60\text{ Hz}$ to $15\text{ kHz}$** (typically flatter in $63\text{ Hz}$–$8\text{ kHz}$). Below $60\text{ Hz}$ and above $10\text{ kHz}$, capsule roll-off, port cavity resonance, and PCB diffraction cause substantial deviation from flat free-field response.
3. **Acoustic Overload Point (AOP)**: Nominal $120\text{ dB SPL}$ (digital full-scale ceiling at $\approx 120\text{ dB SPL}$ RMS for $-26\text{ dBFS}$ sine peak convention), limiting high-level impulsive $L_{\text{Cpeak}}$ headroom compared to studio/measurement condenser capsules.
4. **Supply-Chain & Breakout Variance**: Third-party INMP441 breakout modules vary widely in PCB port aperture geometry, solder reflow cleanliness, decoupling quality, and counterfeit/out-of-spec silicon risk. Each physical unit must be individually screened and calibrated.
5. **Directivity & Enclosure Diffraction**: Uncharacterized PCB and 3D-printed enclosure reflections introduce frequency- and angle-dependent errors above $\approx 2\text{ kHz}$.

## 4. Digital Verification Strategy (Category A vs Category B vs Category C)
- **Category A (Digital DSP Verification)**: Inject synthetic 24-bit PCM signals directly into `AcousticEngine` (`DIGITAL_SELF_TEST` isolated from live telemetry) to prove analytical frequency weighting accuracy, Fast/Slow exponential response, exact RMS-vs-peak scaling, zero-drop accounting, and `QualityFlags` behavior.
- **Category B (Bench Comparison & Guard-Banded Field Calibration)**: Calibrate each physical ESP-0100 + INMP441 unit against an IEC 60942 calibrator (Mode B) and a traceable Class 1 reference SLM (Mode C), requiring independent holdout validation with JCGM 106 guard-band $|\text{error}| + U_{k=2} \le 3.0\text{ dB}$ within the tested level/frequency/gain envelope.
- **Category C (Accredited Pattern Evaluation)**: Required prior to any legal Class 1 conformity claim; explicitly marked `NOT_ACHIEVED`.

## 5. Upgrade Path Toward True Class 1 Electroacoustics
To pursue formal IEC 61672-1/-2 Class 1 type approval in a future hardware revision:
1. Replace INMP441 with an **IEC 61094 WS2F/WS3F** free-field measurement condenser microphone + low-noise IEPE/ICP preamp + 24-bit instrumentation ADC (e.g., AK5552 / CS5381 / ADS127L11) on an acoustically tapered wand.
2. Obtain licensed copies of IEC 61672-1/-2/-3 and verify every normative clause and tolerance table.
3. Submit the completed instrument to an ISO/IEC 17025 accredited electroacoustic and EMC laboratory.
