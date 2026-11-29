# SUARA Narrowband FFT & PSD Validation Report

## Configuration & Window Constants (Verified via `test_dsp_metrology.exe` T07)
- **Default FFT Size**: 4096 points at 48,000 Hz (`df = 11.71875 Hz`), configurable 1024/2048/4096/8192.
- **Window**: Periodic Hann window, measured Coherent Gain = **0.5000** (exact analytical `0.5000`), ENBW = **1.5000 bins** (**17.5781 Hz**).
- **Evidence**: `ESP32/evidence/fft_measured.json`.

## Measured Numerical Results

| Test Metric | Target / Analytical Reference | Measured (C++17 `FftAnalyzer`) | Error | Status |
|---|---:|---:|---:|---|
| Off-bin Parabolic Peak Frequency | 1003.5000 Hz | 1003.3341 Hz | 0.1659 Hz | PASS |
| On-bin Calibrated Amplitude (94 dB SPL sine) | 94.0000 dB SPL | 94.0000 dB SPL | 0.0000 dB | PASS |
| On-bin AES17 Digital Level (-26 dBFS sine) | -26.0000 dBFS | -26.0000 dBFS | 0.0000 dB | PASS |
| One-Sided PSD at Tone Bin | 81.5503 dB re (20 uPa)^2/Hz | 81.5503 dB re (20 uPa)^2/Hz | 0.0000 dB | PASS |

## Shared Feature Export (Edge AI)
`FftAnalyzer` computes spectral centroid, bandwidth, 85% rolloff, Wiener flatness, spectral flux, Shannon entropy, harmonic ratio, and zero-crossing rate once per frame and populates `MeasurementRecord::features` for `audio_classifier` with zero duplicate STFT work.
