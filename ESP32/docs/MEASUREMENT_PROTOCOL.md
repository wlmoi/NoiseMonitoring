# Measurement Protocol Summary (Field, Bench & Calibration)

This summary consolidates SUARA's operational measurement procedures. For complete step-by-step checklists, refer to the dedicated SOP files in `ESP32/measurement_protocols/`:
- [CALIBRATION_SOP.md](../measurement_protocols/CALIBRATION_SOP.md)
- [FIELD_SURVEY_PROTOCOL.md](../measurement_protocols/FIELD_SURVEY_PROTOCOL.md)
- [BENCH_VERIFICATION_PROTOCOL.md](../measurement_protocols/BENCH_VERIFICATION_PROTOCOL.md)

## 1. Mandatory Pre-Measurement Checklist
1. **Instrument Mode**: Select `PRECISION_SLM` for pure low-noise acoustic compliance surveys, or `FULL_MULTIMODAL` when synchronized OV5640 vehicle counting and acoustic classification are required.
2. **Calibration Status**: Inspect the header badge (`Mode B` or `Mode C` active and unexpired). Never report `Mode A (FACTORY_ESTIMATE)` measurements as calibrated survey results.
3. **Pre-Survey 1 kHz Check**: Verify response with a traceable IEC 60942 calibrator (within $\pm 0.5\text{ dB}$ of nominal).
4. **Clock Sync**: Ensure `TIME_UNSYNCHRONIZED` is cleared (NTP, GPS UTC, or manual set).
5. **Hardware & Ambient Setup**: Tripod height $1.2\text{–}1.5\text{ m}$ (or $4.0\text{ m}$ facade), $\ge 3.5\text{ m}$ from reflectors, $60\text{–}90\text{ mm}$ foam windscreen installed, wind $< 5\text{ m/s}$, dry conditions (`IEC 60529 NOT_VERIFIED`).

## 2. Measurement Interval & Metric Selection
| Assessment Purpose | Primary Metrics | Interval / Mode | Reference Standard |
| :--- | :--- | :--- | :--- |
| **General Environmental Monitoring** | $L_{\text{Aeq}}, L_{\text{Zeq}}, L_{\text{Ceq}}, L_{\text{AFmax}}, L_{\text{Cpeak}}, L_{\text{A90}}$ | 1 min / 10 min / 15 min Fixed | ISO 1996-1/-2 (`STANDARD_TEXT_REQUIRED`) |
| **Indonesian Environmental Noise Survey** | $L_{\text{Aeq}}$ sub-intervals → $L_{\text{siang}}, L_{\text{malam}}, L_{\text{SM}}$ | Stationary multi-period schedule | SNI 8427:2017 (`STANDARD_TEXT_REQUIRED`), KEP-48/MENLH/11/1996 (`REGULATORY_VERIFICATION_REQUIRED`) |
| **Spectral / Low-Frequency Diagnostics** | 31-band 1/3-octave ($63\text{ Hz}$–$8\text{ kHz}$ validated core), $L_{\text{Ceq}} - L_{\text{Aeq}}$, 4096-pt FFT | 1 s / 60 s / Session | IEC 61260-1 (`STANDARD_TEXT_REQUIRED`) |
| **Traffic Noise & Vehicle Correlation** | $L_{\text{Aeq}}$, $L_{\text{AE}}$, Event Log + OV5640 vehicle counts (4 classes) | Continuous 60 s + Event triggers | `TEMPORAL_CORRELATION_ONLY` (not single-mic localization) |
| **Spatial Soundscape Mapping** | Coarse $0.002^\circ$ (~222 m) grid energy-averaged $L_{\text{Aeq}}/L_{\text{Ceq}}/L_{\text{Zeq}}$ | Stationary 60 s intervals, fresh GPS $\le 15\text{ s}$ | ISO 12913 acoustic layer only (no perceptual questionnaire) |

## 3. Quality Flag Interpretation & Data Acceptance
Every SUARA `MeasurementRecord` carries an 18-bit `QualityFlags` mask. Operators MUST preserve these flags in reports:
- **Hard Invalid Flags** (exclude interval from compliance averages): `SAMPLE_LOSS`, `DMA_OVERRUN`, `DIGITAL_CLIPPING`, `REFERENCE_UNAVAILABLE`, `FILTER_SETTLING`.
- **Calibration / Range Qualification Flags** (report with caveat): `UNCALIBRATED`, `FACTORY_ESTIMATE`, `PROFILE_EXPIRED`, `PROFILE_MISMATCH`, `BELOW_VALIDATED_RANGE` ($< 43\text{ dBA}$ INMP441 floor margin), `ABOVE_VALIDATED_RANGE` / `ACOUSTIC_OVERLOAD_RISK` ($\ge 115\text{–}120\text{ dB SPL}$), `FREQUENCY_RANGE_UNVALIDATED` ($< 63\text{ Hz}$ or $> 8\text{ kHz}$).
- **Survey Context Flags**: `TIME_UNSYNCHRONIZED`, `INSUFFICIENT_DURATION`, `INSUFFICIENT_COVERAGE`, `ENVIRONMENT_UNVERIFIED`, `STORAGE_FAILURE`.

## 4. Post-Measurement Verification & Reporting
1. Execute post-survey 1 kHz calibrator verification (flag if drift $> 0.5\text{ dB}$, invalidate if $> 1.0\text{ dB}$).
2. Download the HTML report (`/api/report`), raw CSV/JSON measurement journal (`/api/history`), and any WAV recordings (`/api/recordings`).
3. Include the GUM expanded uncertainty $U$ ($k=2$) and explicit non-certified design-target disclosure in all published findings.
