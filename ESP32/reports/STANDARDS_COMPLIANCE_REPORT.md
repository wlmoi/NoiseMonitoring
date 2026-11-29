# SUARA Standards Compliance & Evidence Report

> **Disclaimer**: Official copyrighted IEC/ISO/SNI standard texts are not bundled in this repository; normative clause tables requiring full standard text are marked `STANDARD_TEXT_REQUIRED`. SUARA is an **IEC 61672 Class 1 Design Target**, NOT a certified Class 1 instrument.

## Standards Registry Verification Matrix (20 Standards Audited)

| Standard | Clause Text | Current Evidence State | Scope in SUARA |
|---|---|---|---|
| IEC 61672-1 | STANDARD_TEXT_REQUIRED | `DESIGN_TARGET_DIGITAL_ONLY` | Frequency weightings (A, C, Z), exponential time weightings (Fast 125 ms, Slow 1 s), Leq energy integration, p... |
| IEC 61672-2 | STANDARD_TEXT_REQUIRED | `NOT_VERIFIED_REQUIRES_ACCREDITED_LAB` | Defines full type-approval / pattern evaluation procedures (anechoic directional response, acoustic tonebursts... |
| IEC 61672-3 | STANDARD_TEXT_REQUIRED | `DIGITAL_SELF_TEST_IMPLEMENTED_PERIODIC_LAB_PENDING` | Guides SUARA digital electrical-injection self-tests, 1 kHz acoustic calibrator check workflow, frequency weig... |
| IEC 61260-1 | STANDARD_TEXT_REQUIRED | `DESIGN_TARGET_DIGITAL_ONLY` | Base-10 exact center frequencies (G = 10^(3/10), fr = 1000 Hz), 31 one-third-octave bands from 20 Hz to 20 kHz... |
| IEC 61260-2 | STANDARD_TEXT_REQUIRED | `NOT_VERIFIED_REQUIRES_ACCREDITED_LAB` | Pattern-evaluation methodology for fractional-octave filter banks.... |
| IEC 61260-3 | STANDARD_TEXT_REQUIRED | `DIGITAL_VERIFICATION_IMPLEMENTED_FULL_TEXT_REQUIRED` | Guides SUARA digital sine-sweep and band-attenuation verification of all 31 bands.... |
| IEC 60942 | STANDARD_TEXT_REQUIRED | `EXTERNAL_REFERENCE_REQUIRED` | Reference acoustic calibrator (Class 1, typically 94.0 dB SPL or 114.0 dB SPL at 1000 Hz) used for SUARA Mode ... |
| IEC 61094 | STANDARD_TEXT_REQUIRED | `NOT_APPLICABLE_TO_INMP441_APPLIES_TO_REFERENCE_MIC` | Defines laboratory standard (LS) and working standard (WS) measurement microphones used as traceable acoustic ... |
| ISO/IEC 17025 | STANDARD_TEXT_REQUIRED | `WORKFLOW_ALIGNMENT_ONLY_LAB_ACCREDITATION_EXTERNAL` | Traceability chain documentation, calibration certificate metadata, drift tracking, uncertainty reporting, and... |
| ISO 1996-1 | STANDARD_TEXT_REQUIRED | `METRICS_IMPLEMENTED_ASSESSMENT_PROCEDURAL` | Defines LAeq,T, LAE, Lden/Lday/Levening/Lnight, percentile levels (LAN,T), tonal and impulsive adjustment conc... |
| ISO 1996-2 | STANDARD_TEXT_REQUIRED | `PROTOCOL_DOCUMENTED_FIELD_DEPENDENT` | Field microphone placement, windscreen use, meteorological limits, background-noise corrections, coverage, and... |
| SNI 8427:2017 | STANDARD_TEXT_REQUIRED | `PROTOCOL_ALIGNED_FULL_TEXT_VERIFICATION_REQUIRED` | Indonesian national standard for environmental noise sampling schedules (L1-L7 / Lsiang / Lmalam / LSM) and fi... |
| KEP-48/MENLH/11/1996 | STANDARD_TEXT_REQUIRED | `REFERENCE_ONLY_REGULATORY_VERIFICATION_REQUIRED` | Historical Indonesian ambient noise quality standard reference (Lsiang, Lmalam, LSM thresholds by land-use zon... |
| JCGM 100 | FRAMEWORK_IMPLEMENTED_VERIFY_SPECIFIC_BUDGETS | `IMPLEMENTED_IN_UNCERTAINTY_ENGINE` | Type A and Type B uncertainty evaluation, law of propagation of uncertainty, combined u_c and expanded uncerta... |
| JCGM 106 | FRAMEWORK_IMPLEMENTED | `IMPLEMENTED_FOR_CATEGORY_B_GUARD_BAND` | Decision rules and guard-banding for conformity assessment (acceptance zone shrunk by expanded uncertainty U).... |
| ILAC G8 | FRAMEWORK_IMPLEMENTED | `IMPLEMENTED_IN_CALIBRATION_VALIDATION` | Binary/non-binary decision rules with guard bands (PASS, CONDITIONAL_PASS/INDETERMINATE, FAIL) in calibration ... |
| IEC 61010-1 | STANDARD_TEXT_REQUIRED | `NOT_VERIFIED` | Electrical safety for battery/USB-powered laboratory and field measurement hardware.... |
| IEC 60529 | STANDARD_TEXT_REQUIRED | `NOT_VERIFIED` | Dust and moisture ingress protection of outdoor acoustic monitoring enclosure and microphone membrane/windscre... |
| IEC 61326-1 | STANDARD_TEXT_REQUIRED | `NOT_VERIFIED` | Electromagnetic emissions and immunity (especially critical with onboard Wi-Fi RF and OV5640 pixel clock adjac... |
| IEC 60068 | STANDARD_TEXT_REQUIRED | `NOT_VERIFIED` | Thermal, humidity, and mechanical endurance of outdoor deployment hardware.... |

## Regulatory Assessment Guardrails (ISO 1996 / SNI 8427:2017 / KEP-48/MENLH/11/1996)
- `KEP-48/MENLH/11/1996` is explicitly marked `REGULATORY_VERIFICATION_REQUIRED` so operators verify active Indonesian ministerial regulations before formal compliance reporting.
- `soundscape` and the Web UI Assessment module enforce protocol completeness and GUM guard-band checks and **never** issue legal regulatory pass/fail conclusions when calibration, duration, coverage, or meteorological records are incomplete.
- Safety/EMC/Environmental standards (`IEC 61010-1`, `IEC 60529`, `IEC 61326-1`, `IEC 60068`) are explicitly marked `NOT_VERIFIED`.
