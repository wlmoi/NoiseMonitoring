# References, Standards, Hardware Datasheets, Repositories & Licenses

> **Standards Copyright Notice**: Official IEC, ISO, JCGM, ILAC, and BSN/SNI standards are copyrighted publications and are NOT reproduced verbatim in this repository. Where exact official clauses or complete tolerance tables are needed for formal conformity assessment, entries are marked `STANDARD_TEXT_REQUIRED`.

## 1. Acoustic, Metrology, Regulatory & Hardware Standards
1. **IEC 61672-1:2013** — *Electroacoustics – Sound level meters – Part 1: Specifications* (`STANDARD_TEXT_REQUIRED`; SUARA targets Class 1 digital architecture — NOT certified).
2. **IEC 61672-2:2013 + AMD1:2017** — *Electroacoustics – Sound level meters – Part 2: Pattern evaluation tests* (`STANDARD_TEXT_REQUIRED`; `NOT_VERIFIED`).
3. **IEC 61672-3:2013** — *Electroacoustics – Sound level meters – Part 3: Periodic tests* (`STANDARD_TEXT_REQUIRED`).
4. **IEC 61260-1:2014** — *Electroacoustics – Octave-band and fractional-octave-band filters – Part 1: Specifications* (`STANDARD_TEXT_REQUIRED`; base-10 fractional-octave digital design target).
5. **IEC 61260-2:2016 + AMD1:2017** — *Electroacoustics – Octave-band and fractional-octave-band filters – Part 2: Pattern-evaluation tests* (`STANDARD_TEXT_REQUIRED`; `NOT_VERIFIED`).
6. **IEC 61260-3:2016** — *Electroacoustics – Octave-band and fractional-octave-band filters – Part 3: Periodic tests* (`STANDARD_TEXT_REQUIRED`).
7. **IEC 60942:2017** — *Electroacoustics – Sound calibrators* (`STANDARD_TEXT_REQUIRED`; external Class 1 reference required for Mode B).
8. **IEC 61094 (Parts 1–8)** — *Electroacoustics – Measurement microphones* (`STANDARD_TEXT_REQUIRED`; applies to reference microphones, not INMP441 MEMS).
9. **ISO/IEC 17025:2017** — *General requirements for the competence of testing and calibration laboratories* (`STANDARD_TEXT_REQUIRED`).
10. **ISO 1996-1:2016** — *Acoustics – Description, measurement and assessment of environmental noise – Part 1: Basic quantities and assessment procedures* (`STANDARD_TEXT_REQUIRED`).
11. **ISO 1996-2:2017** — *Acoustics – Description, measurement and assessment of environmental noise – Part 2: Determination of sound pressure levels* (`STANDARD_TEXT_REQUIRED`).
12. **ISO 12913-1 / -2 / -3** — *Acoustics – Soundscape* (referenced for coarse observed acoustic cell layer scope boundary; SUARA does not claim perceptual questionnaire compliance).
13. **SNI 8427:2017** — *Pengukuran tingkat kebisingan lingkungan*, Badan Standardisasi Nasional (BSN), Indonesia (`STANDARD_TEXT_REQUIRED`).
14. **KEP-48/MENLH/11/1996** — *Keputusan Menteri Negara Lingkungan Hidup tentang Baku Tingkat Kebisingan*, Indonesia (`REGULATORY_VERIFICATION_REQUIRED` — confirm active legal status with KLHK before regulatory citation).
15. **JCGM 100:2008 (GUM)** — *Evaluation of measurement data – Guide to the expression of uncertainty in measurement*, BIPM / JCGM.
16. **JCGM 106:2012** — *Evaluation of measurement data – The role of measurement uncertainty in conformity assessment*, BIPM / JCGM.
17. **ILAC-G8:09/2019** — *Guidelines on Decision Rules and Statements of Conformity*, International Laboratory Accreditation Cooperation (ILAC).
18. **IEC 61010-1** — *Safety requirements for electrical equipment for measurement, control, and laboratory use* (`NOT_VERIFIED`).
19. **IEC 60529** — *Degrees of protection provided by enclosures (IP Code)* (`NOT_VERIFIED`).
20. **IEC 61326-1** — *Electrical equipment for measurement, control and laboratory use – EMC requirements* (`NOT_VERIFIED`).
21. **IEC 60068 (Series)** — *Environmental testing* (`NOT_VERIFIED`).
22. **AES17-2020** — *AES standard method for digital audio engineering – Measurement of digital audio equipment* (sine full-scale RMS vs peak dBFS reference convention).

## 2. Hardware Datasheets & Platform Documentation
1. **Espressif Systems — ESP32-S3 Series Datasheet & Technical Reference Manual** (Dual-core Xtensa LX7 @ 240 MHz, 512 KiB SRAM, I2S, LCD/CAM DVP, SDMMC, USB Serial/JTAG, Strapping Pins).
2. **Espressif Systems — ESP32-S3-WROOM-1 / WROOM-1U Datasheet (N16R8)** (16 MiB Quad SPI Flash on GPIO26–32, 8 MiB Octal SPI PSRAM on GPIO33–37).
3. **TDK InvenSense — INMP441 Omnidirectional Microphone with Bottom Port and I2S Digital Output Datasheet (Rev. 1.1)** (Nominal sensitivity $-26\text{ dBFS}$ @ $94\text{ dB SPL}$ $1\text{ kHz}$, $61\text{ dBA}$ SNR / $\approx 33\text{ dBA}$ EIN, $60\text{ Hz}$–$15\text{ kHz}$ $-3\text{ dB}$ response, $120\text{ dB SPL}$ AOP, recommended $100\text{ k}\Omega$ SD pull-down).
4. **OmniVision Technologies — OV5640 5-Megapixel Color CMOS QSXGA Image Sensor Datasheet** (DVP parallel interface, SCCB control, QVGA/JPEG/grayscale output).
5. **Texas Instruments — INA219 Zerø-Drift, Bidirectional Current/Power Monitor with I2C Interface Datasheet** (Optional power monitor).
6. **u-blox — NEO-6 / NEO-7 GPS Receiver Datasheet & NMEA 0183 Protocol Specification** (Optional UART GPS).
7. **Bosch Sensortec — BME280 / Sensirion SHT3x Datasheets** (Optional environmental metadata sensors).

## 3. Espressif & Open-Source Software Repositories
| Repository / Project | Maintainer | License | Role in SUARA |
| :--- | :--- | :--- | :--- |
| **`espressif/esp-idf`** (v5.2.x / v5.3.x) | Espressif Systems | Apache-2.0 | Core RTOS, `driver/i2s_std.h`, `esp_http_server`, `esp_wifi`, `nvs_flash`, `sdmmc`, `littlefs`/VFS |
| **`espressif/esp-dsp`** | Espressif Systems | Apache-2.0 | ESP32-S3 SIMD-accelerated FFT & biquad kernels (with pure C++17 host fallback) |
| **`espressif/esp32-camera`** | Espressif Systems | Apache-2.0 | OV5640 DVP camera driver & PSRAM framebuffer management |
| **`espressif/esp-mqtt`** | Espressif Systems | Apache-2.0 | Non-blocking QoS 1 MQTT client with TLS & LWT support |
| **`PyOctaveBand` / `octave_filter.py`** | Jose M. Requena-Plens (2020) | MIT | Legacy base-10 ANSI S1.11 / IEC 61260 frequency grid reference preserved in `legacy_reference/New_Software/octave_filter.py` |
| **`ikostoski/esp32-i2s-slm`** | Ivan Kostoski | MIT | Historical reference for ESP32 INMP441 I2S SLM and `MIC_OFFSET_DB = 3.0103` sine RMS vs peak dBFS convention |
| **Audio EQ Cookbook** | Robert Bristow-Johnson | Public Domain / Reference | Parametric peaking/shelving SOS biquad equations used in `filter_optimizer` |

## 4. Machine Learning & Computer Vision Reference Datasets (External Training Pipelines)
SUARA's offline training scripts (`ESP32/tools/training/`) support external field datasets; **no proprietary or unverified external dataset claims are fabricated** where datasets are not present locally (embedded prototype weights are explicitly tagged `SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`):
1. **UrbanSound8K** (Salamon, Jacoby & Bello, ACM MM 2014) — Urban environmental sound taxonomy (non-commercial research license; check dataset terms before commercial use).
2. **ESC-50** (Piczak, ACM MM 2015) — 50-class Environmental Sound Classification dataset (CC BY-NC 3.0).
3. **FSD50K** (Fonseca et al., IEEE/ACM TASLP 2021) — Open Freesound dataset (CC licenses per clip).
4. **COCO (Common Objects in Context)** (Lin et al., ECCV 2014) — Vehicle classes (`motorcycle`, `car`, `bus`, `truck`; CC BY 4.0 annotations).
5. **BDD100K** (Yu et al., CVPR 2020) — Roadside driving & traffic scene imagery (BSD-3-Clause / dataset terms).

## 5. Legacy Project Evidence (Read-Only)
- `ESP32/legacy_reference/New_Software/` (extracted read-only from `New_Software.zip`, commit `fe54b7f3ee8627b77874a162027933040d3878c8`).
- `Software/sekar.md` (historical frequency audit, INMP441 floating-SD diagnostics, C-weighting high-frequency error, and 1-second filter reset proof).
- Historical B400/B500 comparison notes audited in `ESP32/legacy_reference/New_Software/docs/CALIBRATION_AND_SOUNDSCAPE.md` (treated strictly as historical diagnostic evidence, never universal correction constants).
