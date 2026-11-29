# On-Device Automatic Calibration & SOS EQ Architecture

> **Metrology Scope**: SUARA's on-device calibration establishes a **Category B Guard-Banded Field/Bench Calibration** (`|error| + U <= 3.0 dB` within the tested operating envelope). It is **NOT** IEC 61672 Class 1 certification.

## 1. Three-Mode Calibration Hierarchy

| Mode | Name | Gain / EQ Applied | Mandatory `QualityFlags` | Intended Use |
| :--- | :--- | :--- | :--- | :--- |
| **Mode A** | Factory Estimate | Nominal INMP441 ($-26.0\text{ dBFS}$ @ $94.0\text{ dB SPL}$, $1\text{ kHz}$), flat unity EQ | `UNCALIBRATED`, `FACTORY_ESTIMATE` | Initial bring-up, qualitative monitoring, education |
| **Mode B** | 1 kHz Acoustic Calibrator | Measured unit-specific scalar sensitivity gain (`g_cal`), flat unity EQ | Cleared for 1 kHz sensitivity; `FREQUENCY_RANGE_UNVALIDATED` if Mode C not run | Single-point traceable IEC 60942 field calibration |
| **Mode C** | Multi-Frequency Reference & Bounded SOS EQ | Measured scalar gain + bounded 4–8 SOS parametric EQ over $63\text{ Hz}$–$8\text{ kHz}$ | Validated within tested level/band range; flags raised outside range | High-accuracy bench/field comparison against Class 1 reference SLM |

## 2. 10-Step Automatic Calibration Wizard (Web UI & Terminal)
Both the embedded Web UI (`Calibration` page) and the Terminal CLI (`cal *`) drive the identical on-device state machine in `components/calibration/`:

1. **Step 1 — Hardware Readiness**: Verifies `zeros_pct == 0%`, `bit_flip_spikes == 0`, `samples_lost == 0`, `dma_overruns == 0`, and settled filters.
2. **Step 2 — Reference Instrument Metadata**: Captures reference calibrator/SLM model, serial/certificate ID, certificate expiry date, reference level (e.g., $94.0$ or $114.0\text{ dB SPL}$), and nominal Type B certificate uncertainty.
3. **Step 3 — Ambient Background Check**: Measures pre-stimulus ambient floor to confirm adequate SNR ($\ge 20\text{ dB}$ below target stimulus).
4. **Step 4 — Automatic Tone Detection (Mode B)**: Monitors 4096-pt FFT for a clean $1000 \pm 15\text{ Hz}$ tone exceeding background by $\ge 20\text{ dB}$ with THD/harmonic rejection and zero clipping.
5. **Step 5 — Stable Acquisition Window**: Requires level stability $\le 0.2\text{ dB}$ across the capture duration with zero sample drops or overloads.
6. **Step 6 — Scalar Sensitivity Estimation**: Solves exact single scalar gain `g_cal` mapping measured RMS to $p_{\text{ref}} = p_0 \cdot 10^{L_{\text{ref}}/20}$.
7. **Step 7 — Multi-Frequency Response Capture (Mode C Optional)**: Acquires stepped-sine, reference pink-noise, or imported paired device/reference CSV intervals (compatible with `New_Software/examples/calibration_*.csv`).
8. **Step 8 — On-Device Bounded SOS Filter Optimization (`filter_optimizer`)**:
   - Fits 4 to 8 cascaded parametric biquad SOS sections across the validated $63\text{ Hz}$–$8\text{ kHz}$ target range.
   - **Hard Safety Constraints**: Gain clamped to $\pm 6.0\text{ dB}$ per section, bounded $Q \in [0.5, 6.0]$, strict pole stability check $|p_k| < 0.995$, deterministic bounded iteration count (runs safely on Core 0 without blocking Core 1 metrology).
   - Never boosts noisy extreme bands ($< 63\text{ Hz}$ or $> 10\text{ kHz}$) to fake a flat chart.
9. **Step 9 — Independent Holdout Validation Gate**:
   - Evaluates candidate profile on **genuinely separate validation data** (never the training window).
   - Computes GUM expanded uncertainty $U = 2 u_c$ (Type A + Type B, never zeroing unknown terms).
   - Applies JCGM 106 / ILAC G8 guard-band rule: passes only if $|\text{error}| + U \le 3.0\text{ dB}$ (or stricter user-configured limit). Failed candidates are rejected and cannot be activated.
10. **Step 10 — Atomic NVS Persistence, Drift Tracking & Rollback**:
    - Writes versioned `CalibrationProfile` with **CRC32**, timestamp, valid A/Z level range, valid frequency mask, and device fingerprint into dedicated `cal_nvs` partition.
    - Retains previous known-good profile slot for one-click `cal rollback`.
    - Logs periodic drift checks (`cal drift`) and automatically sets `PROFILE_EXPIRED` past the configured validity window (default 90 days).

## 3. Protection Against Legacy Calibration Failures
- **No duplicate gain**: Replaces the legacy dual-gain hazard (`edge.cpp` button multiplier `2.3125` + `main.py` profile offsets) with one atomic profile.
- **No hardcoded historical offsets**: Historical B500 errors (Z: $+1.2, +1.4, +1.1\text{ dB}$; A: $+3.55, +3.77, +3.35\text{ dB}$) are NEVER baked into firmware.
- **Range enforcement**: Measurements falling outside the profile's independently validated SPL range or frequency passband automatically raise `BELOW_VALIDATED_RANGE`, `ABOVE_VALIDATED_RANGE`, or `FREQUENCY_RANGE_UNVALIDATED`.
