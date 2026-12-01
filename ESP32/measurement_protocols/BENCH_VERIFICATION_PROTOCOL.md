# Bench Verification & Digital Self-Test Protocol

## 1. Purpose
This protocol defines deterministic **Category A (Digital)** and **Category B (Hardware Bench)** verification checks that must be executed during firmware development, hardware bring-up, and regression testing.

## 2. Category A — Deterministic Digital Verification (Host `g++` & On-Device `DIGITAL_SELF_TEST`)
All DSP tests run identically on native host `g++ -std=c++17` and via the ESP32-S3 `selftest` / `verify` commands using isolated signal injection (telemetry and logging outputs are strictly blocked during `DIGITAL_SELF_TEST`):

1. **PCM Scaling & 3.0103 dB Check**:
   - Inject a $1000\text{ Hz}$ sine wave with peak amplitude $A_{\text{peak}} = 10^{-26/20} \times 2^{23} \approx 420425.73$ counts (`-26.0 dBFS` peak).
   - **Pass**: Steady-state $L_{\text{Zeq}}$, $L_{\text{Aeq}}$, $L_{\text{Ceq}}$ all read $94.00 \pm 0.01\text{ dB SPL}$.
2. **Broadband A & C Weighting Frequency Sweep**:
   - Inject pure sine tones at all 31 base-10 nominal third-octave center frequencies ($20\text{ Hz}$ to $20\text{ kHz}$).
   - **Pass**: Digital A-weighting and C-weighting match analytical IEC 61672-1 pole-zero responses within $\le 0.15\text{ dB}$ ($20\text{ Hz}$–$12.5\text{ kHz}$) and $\le 0.50\text{ dB}$ at $16\text{ kHz}$ (specifically verifying zero $+8.2\text{ dB}$ legacy C-weighting high-frequency error).
3. **31-Band 1/3-Octave Continuous State & Selectivity**:
   - Inject steady-state sine tones at each of the 31 center frequencies for $\ge 3\text{ s}$ across 1-second boundaries.
   - **Pass**: Target band reads $94.00 \pm 0.20\text{ dB}$ with **zero 1-second boundary reset dip** (verifying elimination of the legacy $-1.5\text{ dB}$ error at $20\text{ Hz}$).
4. **Fast (125 ms) & Slow (1 s) Tone-Burst & Decay Check**:
   - Inject rectangularly gated $4\text{ kHz}$ tone bursts ($10\text{ ms}$, $50\text{ ms}$, $200\text{ ms}$, $500\text{ ms}$) and step-off decay.
   - **Pass**: Peak $L_{\text{AF}}$ and $L_{\text{AS}}$ match analytical $10\log_{10}(1 - e^{-T/\tau})$ within $\le 0.10\text{ dB}$.
5. **$L_{\text{Cpeak}}$ Impulse Verification**:
   - Inject known crest-factor sine + impulse signals and verify $L_{\text{Cpeak}} = L_{\text{Ceq}} + 3.01\text{ dB}$ for pure $1\text{ kHz}$ sine.
6. **4096-pt Hann FFT & PSD Check**:
   - Inject coherent $1000\text{ Hz}$ bin-aligned and off-bin sine tones + calibrated white noise.
   - **Pass**: Parabolic peak frequency accuracy $< 0.5\text{ Hz}$, amplitude within $\le 0.05\text{ dB}$, white-noise Parseval/PSD energy within $\le 0.25\text{ dB}$.
7. **Zero / Dead-Mic / Clipping Honesty**:
   - Inject all-zero stream -> verify `valid=false`, `NaN` (JSON `null` in v2), `BELOW_VALIDATED_RANGE` / invalid flags, and **zero emission of fake `0.0 dB` or `14.91 dBZ`**.
   - Inject $\pm (2^{23}-1)$ clipped stream -> verify `DIGITAL_CLIPPING` flag and clip counter increment.
8. **Legacy MQTT & Schema v2 Serialization**:
   - Verify exact 41 keys on `kebisingan/alat1` including `freq_00031_5`, finite JSON values, and valid v2 JSON payloads.

## 3. Category B — Physical Hardware & Acoustic Bench Verification
Execute once physical ESP-0100 + INMP441 hardware is wired:
1. **Cold Continuity & Pin Verification**: With power OFF, beep-test every wire against `PIN_PLANNING.md` and confirm no short between VDD/GND and no conflict with Flash/Octal PSRAM (GPIO26–37) or OV5640.
2. **Power & Clock Rails**: Measure `VDD = 3.30 V ± 0.10 V` at the INMP441 pins, `SCK (GPIO41) ≈ 1.65 V DC`, `WS (GPIO1) ≈ 1.65 V DC`, `L/R = 0.00 V`.
3. **I2S Signal Health (`audio status`)**: Confirm `zeros = 0%`, `bit_flip_spikes = 0`, `lag1_corr > 0.9` during acoustic stimulus, and quiet-room RMS $\approx -87\text{ dBFS}$ ($\approx 33\text{–}40\text{ dBA}$ self-noise + room floor).
4. **Wi-Fi / Camera Coexistence Noise Floor Test**: Compare INMP441 quiet-box floor with (a) Wi-Fi OFF + Camera OFF, (b) Wi-Fi TX active, and (c) OV5640 QVGA active. Verify power-rail/RF coupled noise rise is $< 1.5\text{ dB}$ in validated bands ($63\text{ Hz}$–$8\text{ kHz}$).
5. **Real-Time Stress Test**: Run `FULL_MULTIMODAL` mode (SLM + 31-band + FFT + WebSocket + MQTT + OV5640 vision + WAV recording) for $\ge 30\text{ minutes}$; verify `samples_lost == 0`, `dma_overruns == 0`, DSP block time $< 10.667\text{ ms}$, and stable heap/PSRAM free watermarks.
6. **Acoustic Comparison Bench**: Execute Mode B + Mode C against a calibrated Class 1 reference SLM and verify Category B guard-band $|\text{error}| + U \le 3.0\text{ dB}$ on independent holdout data.
