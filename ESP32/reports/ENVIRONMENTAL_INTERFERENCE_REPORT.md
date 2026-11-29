# SUARA Environmental & Electrical Interference Assessment Report

- **Status**: **Design & Software Guardrails Implemented; Physical Chamber/Field Testing HARDWARE PENDING**.
- **Documented Design Mitigations** (cross-referenced with `ESP32/docs/ELECTRICAL_NOISE_MITIGATION.md` and `ESP32/docs/ACOUSTIC_MECHANICAL_DESIGN.md`):
  - Dedicated 100 kΩ pull-down resistor on INMP441 `SD` (GPIO42) to prevent floating-input garbage when microphone is disconnected or tri-stated.
  - Separate clean 3.3 V LDO / RC decoupling for INMP441 away from OV5640 digital switching and Wi-Fi TX bursts.
  - Continuous 3 Hz 2nd-order Butterworth DC blocker suppresses wind-induced infrasonic DC offset without distorting 20 Hz–20 kHz passband (max 20 Hz error 0.0022 dB).
  - Optional environmental sensor (`environmental_sensor` BME280 + manual temperature/RH/wind/rain metadata) feeds `QF_ENVIRONMENT_UNVERIFIED` whenever environmental verification is absent.
  - `audio_classifier` explicitly includes `wind` and `rain` environmental interference classes (synthetic prototype pending field recordings).
- **Required Physical Bench Tests Before Field Deployment**: Wi-Fi active TX noise-floor delta test, OV5640 active capture noise-floor delta test, acoustic windscreen insertion-loss test, and temperature/humidity sensitivity sweep.
