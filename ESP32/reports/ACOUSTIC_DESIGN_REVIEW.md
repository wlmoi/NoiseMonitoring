# SUARA Verification Acoustic Design Review Report

Cross-reference: [ESP32/docs/ACOUSTIC_DESIGN_REVIEW.md](../docs/ACOUSTIC_DESIGN_REVIEW.md) and [ESP32/docs/ACOUSTIC_CONSULTANT_AUDIT.md](../docs/ACOUSTIC_CONSULTANT_AUDIT.md).

## Independent Verification Audit Verdict
All 14 legacy acoustic deficiencies documented in `docs/ACOUSTIC_CONSULTANT_AUDIT.md` have been traced to actual C++17 firmware components and numerically verified:
1. Band-summed primary Leq eliminated -> verified independent A/C/Z filters (`T02`, `T03`).
2. Block-boundary filter state resets eliminated -> verified 0.00e+00 streaming vs whole-record sample difference (`T04`).
3. Isolated-window resampling eliminated -> verified continuous 6-stage elliptic 2x decimation tree (`T06`).
4. Startup transients handled -> verified `QF_FILTER_SETTLING` exclusion of initial IIR transient (`T04`, `T05`).
5. Peak vs RMS 3.0103 dB error eliminated -> verified 0.000001 dB error at 94 dB SPL (`T01b`).
6. Duplicate calibration gain eliminated -> verified 0.0004 dB post-Mode-B recovery (`T08`).
7. Hardcoded unverified INMP441 EQ removed -> Mode A/B run flat; Mode C bounded +/-6 dB SOS with independent validation (`T09`).
8. Fake 0 dB / 14.91 dBZ on silence eliminated -> verified `NAN` internal / `null` v2 JSON / legacy publish gate (`T04`, `P03`).
9. Invalid vs low-level distinction enforced -> 18 `QualityFlags` + noise floor tracker (`T04`).
10. ESP32-S3 APLL bug removed & clock integrity counters implemented -> verified zero `use_apll=true` (`verify_esp_idf_project.py`).
11. Sample loss & DMA overrun explicitly flagged -> verified `QF_SAMPLE_LOSS | QF_DMA_OVERRUN` (`T04`).
12. Limited calibration replaced by Mode A/B/C with CRC32 & rollback (`T08`, `T09`, `P02`).
13. Missing LCpeak, LAE, Fast/Slow, percentiles added & verified (`T05`).
14. Missing GUM uncertainty & guard-band added & verified (`T10`).

*Historical note*: Historical B500 Z-weighted errors (+1.2, +1.4, +1.1 dB) and A-weighted errors (+3.55, +3.77, +3.35 dB) are strictly treated as historical evidence of legacy flaws, never as universal calibration constants.
