# Standard Operating Procedure: Acoustic Calibration (Modes A, B & C)

## 1. Purpose & Scope
This SOP defines reproducible calibration procedures for the SUARA ESP32-S3 + INMP441 acoustic instrument. Calibration establishes a device-specific, CRC32-protected `CalibrationProfile` valid strictly for the tested hardware unit, enclosure, microphone orientation, level range, and frequency range.

> **Important**: Passing this SOP achieves **Category B Bench/Field Calibration** (target guard-band $|\text{error}| + U \le 3.0\text{ dB}$). It does **NOT** constitute IEC 61672 Class 1 certification.

## 2. Pre-Calibration Hardware Readiness Checklist
Before initiating Mode B or Mode C calibration:
1. Run Power-On Self-Test (`selftest` via Terminal CLI or Web UI) and verify `DIGITAL_SELF_TEST` passes with zero DSP errors.
2. Confirm physical I2S integrity (`audio status`):
   - `zeros_pct == 0.0%`
   - `bit_flip_spikes == 0`
   - `samples_lost == 0`, `dma_overruns == 0`
   - `lag1_corr > 0.85` during speech/tone stimulus
   - Confirm 100 kΩ pull-down resistor is installed on `I2S_SD` (GPIO42) to GND.
3. Warm up the ESP32-S3 + INMP441 assembly for at least **5 minutes** in the target power/Wi-Fi configuration so thermal drift and LDO rails stabilize.
4. Disable any previously active EQ profile (`cal rollback` or Mode A reset) if starting a fresh full characterization.
5. Verify the reference instrument (IEC 60942 Class 1 calibrator and/or traceable Class 1 reference SLM) has a **current, unexpired calibration certificate** and check the reference SLM with its calibrator before and after the session.

## 3. Calibration Modes

### Mode A — Factory Estimate (Default Uncalibrated Baseline)
- Uses INMP441 nominal sensitivity ($-26.0\text{ dBFS}$ peak sine at $94.0\text{ dB SPL}$, $1\text{ kHz}$), `FS_peak = 2^23`, `FS_rms = 2^23 / sqrt(2)`, flat unity EQ.
- Firmware unconditionally sets `UNCALIBRATED` and `FACTORY_ESTIMATE` in `QualityFlags`.
- Suitable only for hardware bring-up, qualitative trending, and educational testing.

### Mode B — Automated 1 kHz Acoustic Calibrator Sensitivity Calibration
1. Seat the INMP441 microphone port into a verified, airtight acoustic adapter mated to an **IEC 60942 Class 1** calibrator ($94.0\text{ dB SPL}$ or $114.0\text{ dB SPL}$ at $1000\text{ Hz}$).
2. Record ambient background noise prior to turning on the calibrator; confirm calibrator level exceeds background by **$\ge 20\text{ dB}$** (recommended $\ge 30\text{ dB}$).
3. Launch the **10-Step Calibration Wizard** in the Web UI (or run `cal start mode_b 94.0` in Terminal).
4. Firmware executes:
   - **Auto tone detection**: verifies dominant FFT peak within $1000 \pm 15\text{ Hz}$ and SNR $\ge 20\text{ dB}$.
   - **Signal integrity checks**: rejects any digital clipping, DMA drops, or excessive harmonic distortion (THD gate).
   - **Stability acquisition**: requires level stability $\le 0.2\text{ dB}$ across the capture window.
   - **Sensitivity gain computation**: computes single scalar calibration gain (`sensitivity_dbfs_at_94db`).
   - **Independent validation window**: re-acquires a separate post-fit window (after re-seating the calibrator when possible) and checks $|\text{residual}| \le 0.3\text{ dB}$.
5. Record the adapter coupling uncertainty in the profile's Type B uncertainty budget.

### Mode C — Multi-Frequency / Comparison Calibration & On-Device SOS EQ Optimization
Use Mode C when pairing SUARA against a traceable Class 1 reference SLM across multiple levels and spectra (or using stepped sine / pink noise / paired CSV):
1. Place SUARA's INMP441 capsule and the reference Class 1 SLM microphone side-by-side (capsule spacing $\le 5\text{ cm}$ where feasible, matched grazing/free-field orientation) in a low-reflection room or outdoor free-field setup, $\ge 1\text{ m}$ from loudspeakers and reflecting walls.
2. Measure at least **two independent sets** of paired intervals (training set and separate holdout validation set):
   - Minimum enforced by software: $\ge 3$ training + $\ge 3$ validation intervals.
   - **Recommended engineering practice**: $\ge 10$ training + $\ge 10$ validation intervals spanning target levels (e.g., $55\text{–}95\text{ dB SPL}$) and diverse spectra (pink noise, road-traffic playback, mid/high-frequency tones) strictly above the INMP441 noise floor ($\ge 45\text{ dBA}$).
   - Never reuse training data as validation data.
3. Legacy-compatible CSV import format (from `New_Software/examples/calibration_*.csv`):
   - Broadband columns: `hardware_gain,device_lzeq,reference_lzeq,device_laeq,reference_laeq` (plus optional paired `device_lceq,reference_lceq`).
   - Full 31-band columns: add `device_<freq_key>,reference_<freq_key>` for all 31 keys in `config/telemetry.py`.
4. Run on-device bounded SOS optimizer (`filter_optimizer`):
   - Fits 4–8 second-order parametric EQ sections over the **validated core target band ($63\text{ Hz}$–$8\text{ kHz}$)** only. Never aggressively boost below $63\text{ Hz}$ or above $10\text{ kHz}$ where self-noise or diffraction dominates.
   - Enforces hard safety bounds: gain cap $\pm 6.0\text{ dB}$, bounded $Q$, strict pole radius $|p| < 0.995$.
5. **Independent Holdout Gate**:
   - Evaluate candidate profile on the separate validation set.
   - Compute Type A + Type B expanded uncertainty $U$ ($k = 2$).
   - Accept and persist to NVS (`cal_nvs`) with CRC32 **only if** $|\text{error}| + U \le 3.0\text{ dB}$ (or strict configured threshold) across tested A, C, Z channels.
   - If validation fails, candidate is rejected and previous valid profile remains untouched.

## 4. Drift Checks & Recalibration Schedule
- Perform a quick $1\text{ kHz}$ calibrator check **before and after** every field survey.
- **Drift $\le 0.5\text{ dB}$**: Acceptable; log drift in `CalibrationProfile` drift history.
- **Drift $0.5\text{–}1.0\text{ dB}$**: Warning; recalibrate before next survey and inspect adapter/port.
- **Drift $> 1.0\text{ dB}$**: Invalidate session measurements; inspect microphone hardware, solder joints, moisture, or capsule damage.
- Profiles expire automatically after the configured validity period (default 90 days for MEMS field units), setting `PROFILE_EXPIRED`.
