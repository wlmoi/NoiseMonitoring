# SUARA Separated Frequency Response Engineering Report

SUARA strictly separates three response layers so digital precision is never conflated with unverified hardware response:

1. **Layer 1 — Digital Weighting Filters (Verified)**:
   - Continuous 3 Hz DC blocker + independent A/C/Z SOS biquads at 48 kHz.
   - Max analytical error (20 Hz–20 kHz): A = **0.0064 dB**, C = **0.0022 dB**, Z = **0.0022 dB**.
   - All 31 one-third-octave bands (6-stage multirate): worst center error = **0.0250 dB**, min +/-1-octave rejection = **48.26 dB**.
2. **Layer 2 — Optional Mode C Digital Microphone Compensation (Numerically Verified Only)**:
   - Disabled by default in Mode A and Mode B (no hidden fixed INMP441 EQ!).
   - When calibrated in Mode C, bounded 4–8 SOS peaking cascade (+/-6 dB cap, pole radius < 0.995) reduced synthetic validation RMS error from 1.4894 dB to 0.4558 dB.
3. **Layer 3 — Complete Electroacoustic Instrument (INMP441 + Breakout PCB + Enclosure)**:
   - **Status**: `HARDWARE_PENDING` (NOT physically characterized yet).
   - **Known INMP441 Datasheet Limitations**: -3 dB acoustic bandwidth ~60 Hz – 15 kHz, ~33 dBA EIN (61 dBA SNR), 120 dB SPL AOP, high counterfeit/breakout variance.
   - **Validated Operating Band Target**: **63 Hz – 8 kHz** (indices 5..26); bands 20–50 Hz and 10–20 kHz are explicitly tagged `EXTENDED_UNVALIDATED_INMP441` in both firmware (`OctaveBandInfo::validated_hw_range`) and Web UI.
