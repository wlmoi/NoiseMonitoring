# IEC 61672 Class 1 Design Target Gap Analysis

> **Explicit Statement**: SUARA is an **IEC 61672 Class 1 Design Target** instrument architecture. It is **NOT IEC 61672 Class 1 Certified** and MUST NOT be represented as a legally certified Class 1 sound level meter.

## What SUARA Achieves Today (Category A — Digital Metrology Verified)
- Continuous 48 kHz 24-bit PCM processing with zero 3.0103 dB peak/RMS bias (0.000001 dB error).
- Independent broadband A/C/Z filters matching analytical IEC 61672-1 formulas within **0.0064 dB** across 20 Hz–20 kHz.
- Continuous 31-band base-10 (`G = 10^(3/10)`) multirate one-third-octave bank (worst center error **0.0250 dB**).
- Double-precision Fixed & Rolling Leq, Fast/Slow exponential time weighting, sample-domain LCpeak, LAE, 0.1 dB histogram percentiles, GUM uncertainty engine, and explicit 18-bit `QualityFlags`.

## Remaining Gaps Preventing IEC 61672 Class 1 Certification (Category C)
1. **Microphone Transducer Limits (INMP441)**: Consumer MEMS capsule (~33 dBA EIN, 61 dBA SNR, 60 Hz–15 kHz -3 dB response, breakout/counterfeit variance) cannot satisfy full Class 1 acoustic self-noise, free-field flat response up to 20 kHz, and directional uniformity without replacing the transducer with a qualified IEC 61094 measurement microphone + low-noise front-end.
2. **Acoustic Enclosure & Free-Field Diffraction**: Physical housing geometry, windscreen, and directional response (0°/30°/90°/180°) are not anechoically tested.
3. **Environmental & Stability Qualification**: Temperature (-10 °C to +50 °C), humidity (25%–90% RH), static pressure, and long-term drift have not been chamber-tested.
4. **EMC / RF Immunity (IEC 61326-1)**: Active Wi-Fi/BLE RF emission from ESP32-S3 in close proximity to the microphone breakout requires physical RF-susceptibility verification.
5. **Intersample Peak Reconstruction**: `LCpeak` is currently sample-domain at 48 kHz; true intersample peak for very short impulses requires 4x oversampling or analog peak detection.
6. **Licensed Standard Text & Accredited Pattern Evaluation**: Normative clause tables remain `STANDARD_TEXT_REQUIRED`; IEC 61672-2 / IEC 61260-2 pattern evaluation and IEC 61672-3 periodic tests must be conducted by an ISO/IEC 17025 accredited laboratory.
