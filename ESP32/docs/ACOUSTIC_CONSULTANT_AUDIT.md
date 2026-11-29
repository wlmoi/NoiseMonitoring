# Senior Acoustic Consultant Audit — Legacy `New_Software.zip` (All 14 Deficiencies)

> **Audited Source**: `ESP32/legacy_reference/New_Software/` (extracted read-only from `New_Software.zip`, commit `fe54b7f3ee8627b77874a162027933040d3878c8`) and cross-referenced with project evidence (`Software/sekar.md`, B400/B500 reports referenced in `docs/CALIBRATION_AND_SOUNDSCAPE.md`).  
> **Target**: Standalone ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100) + INMP441 + OV5640 (**IEC 61672 Class 1 Design Target — NOT Certified**).

## 1. Executive Verdict
The legacy `New_Software/` Python refactor cleanly improved software engineering hygiene (ring-buffer overflow fixes, GPS log sanitization, figure cleanup, opt-in CSV calibration, and 75 compatibility tests), **but deliberately froze all legacy acoustic DSP math and firmware tokens for backward compatibility**. Consequently, **14 severe acoustic and metrological deficiencies** remained active in the measurement chain.

SUARA's standalone ESP32-S3 C++17 firmware resolves every software-addressable deficiency (Items 1–14 below) while remaining 100% transparent about remaining physical INMP441 hardware limitations and accredited laboratory certification requirements.

---

## 2. Comprehensive Audit of All 14 Legacy Acoustic Deficiencies

### Deficiency 1 — Band-Summed Broadband $L_{\text{Aeq}}$, $L_{\text{Zeq}}$, and $L_{\text{Ceq}}$ (Non-Standard Weighting)
- **Legacy Evidence**: `main.py` lines 445–456 compute `leq_bands_weighted_a = leq_bands_raw + A_WEIGHTING_CORRECTIONS`, `leq_bands_weighted_c = leq_bands_raw + C_WEIGHTING_CORRECTIONS`, then sum linear band powers to obtain `leq_total_weighted_a`, `leq_total_weighted_c`, and `leq_total_raw`.
- **Additional Critical Bug Discovered**: `C_WEIGHTING_CORRECTIONS` (`main.py` lines 145–179) is shifted above $1.6\text{ kHz}$: it lists `0.0` at $1.6\text{–}3.15\text{ kHz}$ and `-3.0` at $20\text{ kHz}$ instead of IEC 61672-1 values (`-0.1` at $1.6\text{ kHz}$ down to `-11.2` at $20\text{ kHz}$), producing up to **$+8.2\text{ dB}$ error in $L_{\text{Ceq}}$ at high frequencies**!
- **Metrological Impact**: Violates IEC 61672-1 architecture; static center-frequency offsets distort tones near band edges where the A-weighting slope is steep (e.g., $20\text{–}250\text{ Hz}$), and overlapping filter skirts double-count energy at crossover frequencies unless exact power-complementary filters are verified.
- **SUARA Fix**: Independent continuous time-domain SOS IIR A-weighting, C-weighting, and Z-weighting broadband filters (`components/weighting_filters/`) verified directly against IEC 61672-1 analytical pole-zero transfer functions. Band-summed total is preserved strictly as a separate diagnostic cross-check (`band_sum_diagnostic_db`).

### Deficiency 2 — Filter State Discontinuities (1-Second Zero-State Reset)
- **Legacy Evidence**: `OctaveFilterBank.filter_signal_to_leq_bands()` (`main.py` lines 344–355) invokes stateless `signal.sosfilt(sos, sd)` with default zero initial state (`zi=None`) on every 1-second block.
- **Metrological Impact**: Low-frequency 6th-order Butterworth bandpass filters have long impulse responses; resetting state every second truncates signal energy, causing verified steady-state attenuation of **$-1.5\text{ dB}$ at $20\text{ Hz}$, $-0.9\text{ dB}$ at $31.5\text{ Hz}$, and $-0.4\text{ dB}$ at $63\text{ Hz}$** (confirmed in `Software/sekar.md`).
- **SUARA Fix**: Persistent per-section Direct Form II Transposed filter states (`w0, w1`) maintained continuously across every 512-sample block in both broadband weighting filters and all 31 fractional-octave bands.

### Deficiency 3 — Isolated-Window Resampling Artifacts
- **Legacy Evidence**: `main.py` line 347 calls `signal.resample_poly(x, up=1, down=down)` independently on each 48,000-sample block with downsampling factors up to `500` (`octave_filter.py` line 67).
- **Metrological Impact**: Zero-padded polyphase FIR edge transients contaminate the start and end of every 1-second block and break phase continuity across boundaries.
- **SUARA Fix**: Shared continuous stateful multirate decimation pyramid ($48\text{k} \to 24\text{k} \to 12\text{k} \to 6\text{k} \to 3\text{k} \to 1.5\text{k} \to 750\text{ Hz}$) with continuous anti-aliasing IIR/FIR states and verified stopband rejection prior to decimation.

### Deficiency 4 — Unmanaged Filter Startup Transients
- **Legacy Evidence**: `edge.cpp` lines 268–279 run only 4 warmup blocks ($0.5\text{ s}$) after USB reconnect, while `DC_BLOCKER` has pole $p = 0.999975$ ($\tau = \frac{1}{48000 \times 2.5\times 10^{-5}} \approx 0.833\text{ s}$, requiring $> 4\text{ s}$ for $99\%$ settling, decaying only $-5.2\text{ dB}$ per $0.5\text{ s}$!). Neither `edge.cpp` nor `main.py` flags settling intervals.
- **Metrological Impact**: Startup DC step and post-glitch filter ringing pollute initial seconds of measurement and can masquerade as low-frequency noise.
- **SUARA Fix**: Well-conditioned continuous DC blocker (~5 Hz cutoff, rapid settling) + explicit startup settling gate that sets `FILTER_SETTLING` in `QualityFlags` and suppresses settled metrology validity until transients decay below $-80\text{ dB}$.

### Deficiency 5 — PCM Normalization & $-3.0103\text{ dB}$ Peak-vs-RMS Bug
- **Legacy Evidence**: `main.py` lines 59–63:
  ```python
  MIC_SENSITIVITY = -26  # dBFS
  MIC_REF_DB = 94.0
  MIC_OFFSET_DB = 0.0  # 3.0103  # 2-channel correction (keep if mono: set 0)
  MIC_REF_AMPL = pow(10, MIC_SENSITIVITY / 20) * ((1 << (MIC_BITS - 1)) - 1)
  ```
- **Metrological Impact**: The INMP441 specification ($-26\text{ dBFS}$ at $94\text{ dB SPL}$, $1\text{ kHz}$) follows the standard AES17/IEC digital full-scale sine convention where a $0\text{ dBFS}$ sine has peak amplitude $2^{23}$ and RMS amplitude $2^{23}/\sqrt{2}$. Dividing signal **RMS** by **peak** reference `MIC_REF_AMPL` with `MIC_OFFSET_DB = 0.0` (misinterpreting `3.0103` as a "2-channel correction") biases **every single legacy reading $-3.0103\text{ dB}$ low**!
- **SUARA Fix**: Explicit RMS full-scale reference `FS_peak = 8388608.0` ($2^{23}$), `FS_rms_sine = FS_peak / sqrt(2.0)`, converting 24-bit signed PCM directly to Pascals ($p_0 = 20\,\mu\text{Pa}$), numerically verified to $\pm 0.01\text{ dB}$ on a $-26\text{ dBFS}$ peak $1\text{ kHz}$ sine ($= 94.00\text{ dB SPL}$).

### Deficiency 6 — Duplicate / Unmanaged Gain Stages
- **Legacy Evidence**: `edge.cpp` stores a button-adjusted `multiplier` in NVS (historically stuck at `2.3125` $= +7.28\text{ dB}$ while debugging a broken mic!), transmits it in header field `calibration_multiplier`, `main.py` line 426 multiplies `samples = raw_samples * calib`, AND `core/calibration.py` can layer `band_offsets_db` on top.
- **Metrological Impact**: Risk of silent double-calibration, coarse $0.0625$ linear step size ($\approx 0.5\text{ dB}$ near $1.0$), and accidental hardware button bump altering calibration in the field.
- **SUARA Fix**: Single authoritative calibrated sensitivity gain + optional bounded SOS EQ stored atomically inside a versioned, CRC32-protected `CalibrationProfile` in `cal_nvs`. No duplicate gain multiplication anywhere in the pipeline.

### Deficiency 7 — Fixed Unverified Hardcoded INMP441 EQ
- **Legacy Evidence**: `edge.cpp` lines 111–115 hardcode a single 1-SOS filter `INMP441 = {1.002293656656743, {{-1.984311..., 0.984433..., 1.988892..., -0.988954...}}}` unconditionally for every device.
- **Metrological Impact**: Individual INMP441 breakouts vary by $\pm 3\text{ dB}$ in sensitivity and exhibit enclosure/port-dependent resonances; applying a fixed third-party EQ derived for a different PCB/capsule introduces uncharacterized bias.
- **SUARA Fix**: Unity/flat default response in Mode A (`FACTORY_ESTIMATE`) and Mode B (scalar sensitivity only); frequency-response SOS EQ (4–8 bounded sections, $\pm 6\text{ dB}$ cap, $|p| < 0.995$) is fitted ONLY from unit-specific Mode C reference measurements and gated by independent holdout validation.

### Deficiency 8 — Fake `0.0 dB` and `14.91 dBZ` Outputs on Zero / Invalid Input
- **Legacy Evidence**: `main.py` line 353 sets each band to `0.0` when `rms <= 1e-10`; `penjumlahan_log.py` line 20 returns `0.0` on low energy. Summing 31 bands of `0.0 dB` (`10**(0/10) = 1.0` each) produces $10\log_{10}(31) = \mathbf{14.91\text{ dBZ}}$ and $\mathbf{11.9\text{ dBA}}$ whenever the microphone is completely dead/disconnected!
- **Metrological Impact**: A broken or disconnected microphone publishes plausible-looking "quiet room" telemetry to InfluxDB/Grafana indefinitely.
- **SUARA Fix**: Emit `NAN` (`valid = false`, serialized as JSON `null` in MQTT v2 and `--.-` in Web UI) whenever signal energy is zero or invalid, and gate invalid legacy `kebisingan/alat1` publication.

### Deficiency 9 — No Distinction Between Invalid Sensor Data vs Genuine Low-Level Sound
- **Legacy Evidence**: Neither `edge.cpp` nor `main.py` distinguishes (a) exact-zero dead I2S line, (b) floating-SD random bit flips (`2^k` spikes, lag-1 correlation $\approx 0$), (c) microphone self-noise floor ($\approx 33\text{ dBA}$ EIN), or (d) genuine quiet ambient sound.
- **Metrological Impact**: Hardware failures recorded in `Software/sekar.md` (floating SD producing $+1\text{ dB/band}$ white-noise slope at $57\text{–}81\text{ dB}$) were indistinguishable from real acoustic measurements in downstream dashboards.
- **SUARA Fix**: `audio_integrity` continuously computes zero-sample fraction, lag-1 autocorrelation, $2^k$ bit-flip anomaly metrics, digital clipping count, and noise-floor margins, populating all **18 explicit `QualityFlags`**.

### Deficiency 10 — Unverified Clock Accuracy & Invalid `use_apll = true` on ESP32-S3
- **Legacy Evidence**: `edge.cpp` line 145 sets `.use_apll = true` (ESP32-S3 has **no APLL**!), ignores the return code of `i2s_driver_install()`, and runs no sample-rate / clock drift monitoring. Raspberry Pi also had no RTC, allowing wall-clock jumps.
- **Metrological Impact**: Actual I2S sample rate could deviate from nominal $48\,000\text{ Hz}$ without detection, shifting filter cutoff frequencies and time-integration windows.
- **SUARA Fix**: ESP-IDF v5 standard I2S clock configuration validated explicitly for ESP32-S3 (`I2S_CLK_SRC_DEFAULT` / PLL_F160M fractional divider with exact achieved rate reporting), monotonic `esp_timer_get_time()` clock-drift estimation (`clock status`), and `TIME_UNSYNCHRONIZED` flagging when wall clock is unset.

### Deficiency 11 — Sample Loss & DMA Overrun Risk
- **Legacy Evidence**: `edge.cpp` sets `setCpuFrequencyMhz(80)`, DMA buffer `8 × 512 = 4096` samples ($85.3\text{ ms}$) while blocking to read $6000$ samples ($125\text{ ms}$) and synchronously writing $24\,032$ bytes over USB Serial in a single super-loop; `main.py` drops full-queue frames without flagging affected $L_{\text{eq}}$ intervals.
- **Metrological Impact**: Silent audio gaps corrupt time-weighted levels, $L_{\text{eq}}$ durations, and transient capture (`sekar.md` observed frame intervals jumping to $237\text{ ms}$).
- **SUARA Fix**: Dual-core 240 MHz execution, Core 1 pinned DMA/DSP, internal DMA SRAM buffering $\ge 160\text{ ms}$, non-blocking queues, `uint64_t` expected/acquired/processed/lost sample accounting, and automatic `SAMPLE_LOSS` / `DMA_OVERRUN` / `INSUFFICIENT_COVERAGE` quality flagging.

### Deficiency 12 — Limited Reference Calibration & Unvalidated Operating Range
- **Legacy Evidence**: Historical B500 validation had only 3 high-level white-noise points (Z errors $+1.2, +1.4, +1.1\text{ dB}$; A errors $+3.55, +3.77, +3.35\text{ dB}$). No on-device 1 kHz acoustic calibrator workflow, no profile expiry, no drift log, and no frequency-response optimizer existed.
- **Metrological Impact**: Insufficient evidence to generalize calibration across spectra, sound levels, or microphone units.
- **SUARA Fix**: Complete Mode A/B/C calibration engine with automated 1 kHz tone detection & stability gates, bounded SOS EQ optimizer with independent holdout gate, valid level/frequency range enforcement (`BELOW_VALIDATED_RANGE`, `ABOVE_VALIDATED_RANGE`, `FREQUENCY_RANGE_UNVALIDATED`), expiry (`PROFILE_EXPIRED`), and drift history.

### Deficiency 13 — Missing Time-Domain $L_{\text{Cpeak}}$ and Exponential Fast/Slow Time Weightings
- **Legacy Evidence**: `main.py` computed only 1-second and 60-second $L_{\text{eq}}$; it had **no** Fast ($125\text{ ms}$) or Slow ($1\text{ s}$) exponential detectors (`LAF`, `LAS`, `LAFmax`), **no** $L_{\text{Cpeak}}$, **no** statistical percentiles (`LA10`, `LA50`, `LA90`, `LA95`), and **no** exposure (`LAE`, `Lden`) metrics.
- **Metrological Impact**: Unable to assess impulsive noise, peak exposure limits, or standard ISO 1996 / SNI 8427 statistical indicators.
- **SUARA Fix**: Dedicated continuous `time_weighting` component (Fast/Slow exponential detectors + time-domain `LCpeak` with explicit sample-domain vs intersample peak documentation), `statistical_acoustics` (0.1 dB bounded histogram), `exposure_analysis`, `event_detector`, and `tonal_analysis`.

### Deficiency 14 — Missing Measurement Uncertainty Budget & Decision Rules
- **Legacy Evidence**: Legacy output reported bare point estimates (`LAeq=71.2 dBA`) with zero uncertainty bounds and no guard-banded conformity evaluation.
- **Metrological Impact**: Violates JCGM 100 (GUM) and JCGM 106 / ILAC G8 metrology principles; users cannot assess whether a reading near a threshold is statistically distinguishable from the limit.
- **SUARA Fix**: Dedicated `uncertainty` component implementing GUM Type A + Type B structured uncertainty budgets ($k=2$ expanded uncertainty $U$), never zeroing unknown contributors, and computing Category B guard-band evaluation ($|\text{error}| + U \le 3.0\text{ dB}$) clearly separated from IEC Class 1 conformity.

---

## 3. Summary Audit Table

| # | Legacy Deficiency | Legacy Severity | SUARA Resolution | Verification Category |
| :-: | :--- | :--- | :--- | :-: |
| 1 | Band-summed $L_{\text{Aeq}}/L_{\text{Zeq}}/L_{\text{Ceq}}$ + broken C-table (+8.2 dB) | **Critical** | Independent continuous A/C/Z SOS filters | Cat A |
| 2 | 1 s filter state reset (-1.5 dB @ 20 Hz) | **Critical** | Persistent continuous filter states | Cat A |
| 3 | Isolated-window `resample_poly` | **High** | Continuous shared multirate decimation pyramid | Cat A |
| 4 | Unmanaged startup transients | **High** | Fast-settling DC blocker + `FILTER_SETTLING` gate | Cat A |
| 5 | Peak-vs-RMS `-3.0103 dB` scaling bug | **Critical** | Exact `FS_rms = 2^23 / sqrt(2)` verified to $\pm 0.01\text{ dB}$ | Cat A |
| 6 | Duplicate/coarse gain stages (`2.3125` stuck) | **High** | Single atomic CRC32 `CalibrationProfile` | Cat A/B |
| 7 | Fixed unverified INMP441 EQ | **High** | Unity default; unit-specific bounded SOS EQ (Mode C) | Cat B |
| 8 | Fake `0.0 dB` / `14.91 dBZ` on zero input | **Critical** | `NaN`/`null`/`valid=false` + legacy publish gate | Cat A |
| 9 | No invalid vs low-level distinction | **Critical** | `audio_integrity` diagnostics + 18 `QualityFlags` | Cat A |
| 10 | Missing clock verification & S3 `use_apll=true` | **High** | ESP32-S3 PLL I2S clock + drift estimation + time flag | Cat A/B |
| 11 | 80 MHz / 85 ms DMA sample loss risk | **High** | 240 MHz Core 1 DMA ($\ge 160\text{ ms}$) + `uint64_t` drop counters | Cat A/B |
| 12 | Limited 3-point ref calibration | **High** | Mode A/B/C wizard + holdout gate + drift/expiry | Cat B |
| 13 | Missing $L_{\text{Cpeak}}$, F/S, $L_N$, $L_{\text{AE}}$ | **High** | Full IEC/ISO metric suite in C++17 | Cat A |
| 14 | Missing GUM uncertainty & guard-banding | **High** | JCGM 100/106 / ILAC G8 uncertainty engine | Cat A/B |
