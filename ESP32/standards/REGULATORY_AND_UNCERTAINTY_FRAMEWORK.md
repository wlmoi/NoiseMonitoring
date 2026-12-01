# Regulatory, Metrology, Uncertainty & Safety Standards Framework

> **Notice**: Official licensed standard texts are not included in this repository. Exact clause numbers and normative tables are marked `STANDARD_TEXT_REQUIRED`. Hardware safety, ingress, EMC, and environmental standards are explicitly marked **`NOT_VERIFIED`**.

## 1. Acoustic Calibration & Traceability Standards

### IEC 60942 (Sound Calibrators) — `STANDARD_TEXT_REQUIRED`
- Defines Class LS, Class 1, and Class 2 acoustic calibrators (commonly $94.0\text{ dB SPL}$ or $114.0\text{ dB SPL}$ at $1000\text{ Hz}$).
- **Role in SUARA**: Mode B automatic sensitivity calibration and pre/post-survey field verification.
- **MEMS Coupling Caveat**: Commercial IEC 60942 calibrators fit standard $1\text{-inch}$ or $1/2\text{-inch}$ cylindrical condenser microphones. Coupling a calibrator to an INMP441 breakout PCB requires a custom rigid, airtight acoustic adapter cavity. Adapter leakage or Helmholtz cavity volume shift introduces additional Type B uncertainty that MUST be experimentally characterized against a reference SLM before trusting Mode B alone.

### IEC 61094 (Measurement Microphones) — `STANDARD_TEXT_REQUIRED`
- Specifies laboratory standard (LS) and working standard (WS) microphones used as acoustic transfer standards.
- **Role in SUARA**: Applies to the **reference measurement microphone / Class 1 SLM** used to calibrate SUARA — NOT to the INMP441 MEMS sensor itself.

### ISO/IEC 17025 (Testing & Calibration Laboratories) — `STANDARD_TEXT_REQUIRED`
- Governs laboratory competence, unbroken metrological traceability, calibration certificates, and uncertainty statements.
- **Role in SUARA**: SUARA is an embedded instrument, not an accredited laboratory; however, its `CalibrationProfile` schema preserves traceability metadata (reference instrument ID, certificate expiry, calibration date, operator ID, environmental conditions, drift log, and CRC32 integrity).

## 2. Environmental Noise Assessment & Indonesian Regulatory Context

### ISO 1996-1 & ISO 1996-2 — `STANDARD_TEXT_REQUIRED`
- **ISO 1996-1**: Defines fundamental environmental descriptors implemented by SUARA: $L_{\text{Aeq},T}$, $L_{\text{AE}}$, $L_{\text{day}}$, $L_{\text{evening}}$, $L_{\text{night}}$, $L_{\text{den}}$, percentile exceedance levels ($L_{\text{A10}}$, $L_{\text{A50}}$, $L_{\text{A90}}$, $L_{\text{A95}}$), and tonal/impulsive penalty concepts.
- **ISO 1996-2**: Governs field determination of sound pressure levels (microphone height $1.2\text{–}1.5\text{ m}$ or $4\text{ m}$ per site rules, windscreen usage, wind speed $< 5\text{ m/s}$, background-noise corrections, coverage qualification, and field uncertainty). SUARA records coverage percentages and flags `INSUFFICIENT_DURATION`, `INSUFFICIENT_COVERAGE`, and `ENVIRONMENT_UNVERIFIED`.

### SNI 8427:2017 (Indonesian National Standard) — `STANDARD_TEXT_REQUIRED`
- *Pengukuran tingkat kebisingan lingkungan* (BSN, 2017).
- Defines Indonesian environmental noise sampling schedules (e.g., daytime $L_{\text{siang}}$ and nighttime $L_{\text{malam}}$ sub-intervals leading to $L_{\text{SM}}$) and measurement reporting practices.
- **Action Required**: Consult the official BSN publication of SNI 8427:2017 to verify exact sub-interval durations, minimum instrument class requirements, and regulatory reporting templates before using SUARA in formal Indonesian environmental impact assessments (AMDAL/UKL-UPL).

### KEP-48/MENLH/11/1996 — `REGULATORY_VERIFICATION_REQUIRED`
- *Keputusan Menteri Negara Lingkungan Hidup Nomor KEP-48/MENLH/11/1996 tentang Baku Tingkat Kebisingan*.
- Historically establishes Indonesian ambient noise level limits by land-use zone (residential, commercial, industrial, hospital/school, etc.) evaluated via $L_{\text{SM}}$.
- **Mandatory Regulatory Verification Notice**: Because environmental regulations may be updated, amended, or superseded by subsequent KLHK (Ministry of Environment and Forestry) ministerial decrees or government regulations (PP), operators MUST verify current Indonesian legal applicability before citing KEP-48/MENLH/11/1996 in legal or compliance documents. Furthermore, legal compliance monitoring requires legally accepted calibrated instrumentation.

## 3. Measurement Uncertainty & Conformity Decision Rules

### JCGM 100 (GUM — Guide to the Expression of Uncertainty in Measurement)
SUARA's `uncertainty` component implements the GUM framework:
- **Type A** standard uncertainty from repeated observations: $u_A = s / \sqrt{n}$.
- **Type B** standard uncertainties from rectangular ($a/\sqrt{3}$), triangular ($a/\sqrt{6}$), or normal ($U_{\text{cert}}/k$) distributions covering:
  1. Reference calibrator / reference SLM certificate uncertainty
  2. Acoustic coupling / free-field placement uncertainty
  3. Residual frequency-response deviation across target spectrum
  4. Level linearity uncertainty across operating dynamic range
  5. Temperature & humidity sensitivity uncertainty
  6. Long-term sensitivity drift between calibration checks
  7. Digital quantization / DSP numerical error (typically negligible, $\ll 0.05\text{ dB}$, when verified)
- **Combined standard uncertainty**:
  $$u_c = \sqrt{\sum_i c_i^2 u_i^2 + 2 \sum_{i < j} c_i c_j r_{ij} u_i u_j}$$
- **Expanded uncertainty** ($\approx 95\%$ coverage): $U = k \cdot u_c$ with $k = 2$.
- **Strict Honesty Rule**: Unknown Type B contributors are NEVER silently set to `0.0`. Missing entries retain conservative default bounds and raise `UNCERTAINTY_INCOMPLETE` / `ENVIRONMENT_UNVERIFIED` metadata warnings.

### JCGM 106 & ILAC G8 (Decision Rules & Guard-Banding)
For **Category B** field comparison validation (tolerance $T = 3.0\text{ dB}$):
- **Guarded Acceptance (`PASS`)**: $|\text{error}| + U \le T$
- **Indeterminate / Conditional (`CONDITIONAL`)**: $|\text{error}| \le T < |\text{error}| + U$ (cannot prove conformity at 95% confidence; requires tighter uncertainty or rejection for strict compliance)
- **Rejection (`FAIL`)**: $|\text{error}| > T$

This Category B decision rule is **strictly separate** from IEC 61672 Class 1 conformity (Category C).

## 4. Electrical Safety, Enclosure Ingress, EMC & Environmental Standards (`NOT_VERIFIED`)

| Standard | Domain | SUARA Status | Engineering Notes |
| :--- | :--- | :--- | :--- |
| **IEC 61010-1** | Electrical safety for measurement equipment | **`NOT_VERIFIED`** | Low-voltage 5 V USB / Li-ion battery supply; no formal safety isolation, fault, or dielectric testing conducted. |
| **IEC 60529** | Enclosure ingress protection (IP code) | **`NOT_VERIFIED`** | Prototype 3D-printed enclosure and exposed MEMS acoustic port have no verified IP rating; protect from direct rain/dust. |
| **IEC 61326-1** | EMC emissions & immunity for measurement equipment | **`NOT_VERIFIED`** | Co-located Wi-Fi 2.4 GHz radio and OV5640 camera clock pose conducted/radiated interference risks to I2S audio; mitigations documented in `ELECTRICAL_NOISE_MITIGATION.md`, lab testing unperformed. |
| **IEC 60068** | Environmental testing (thermal, humidity, vibration, shock) | **`NOT_VERIFIED`** | No climatic chamber or vibration qualification performed on ESP-0100 + INMP441 assembly. |
