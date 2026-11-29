# Environmental Noise Field Survey Protocol

> **Alignment**: Aligned with **ISO 1996-1**, **ISO 1996-2**, and **SNI 8427:2017** operational principles (`STANDARD_TEXT_REQUIRED` for exact legal procedures). Regulatory reference **KEP-48/MENLH/11/1996** requires current Indonesian KLHK legal status verification (`REGULATORY_VERIFICATION_REQUIRED`).

## 1. Pre-Deployment Preparation
1. **Calibration Verification**: Confirm an active, unexpired `CalibrationProfile` (Mode B or Mode C) is loaded and matches the physical unit. Perform a pre-survey $1\text{ kHz}$ calibrator verification check and record the reading.
2. **Time Synchronization**: Synchronize the ESP32-S3 clock via NTP (Wi-Fi), GPS UTC fix, or manual Web UI/CLI clock set before logging; unsynchronized clocks raise `TIME_UNSYNCHRONIZED`.
3. **Storage & Power**:
   - Verify MicroSD free capacity if continuous PCM24 WAV recording ($144\text{ kB/s} \approx 518.4\text{ MB/hour}$) is enabled.
   - Verify battery state of charge and thermal clearance (see `POWER_BUDGET.md`).
4. **Windscreen & Weather Protection**:
   - Fit an acoustically transparent open-cell polyurethane foam windscreen (diameter $\ge 60\text{–}90\text{ mm}$ recommended) over the microphone port/wand.
   - Remember the enclosure is **`IEC 60529 NOT_VERIFIED`**: do NOT expose the unsealed ESP-0100 or INMP441 port to direct rain or condensing fog.

## 2. Microphone Placement & Site Geometry
1. **Height**: Mount the microphone on a rigid tripod at **$1.2\text{ m}$ to $1.5\text{ m}$** above ground level (or $4.0\text{ m}$ for multi-story residential facade evaluations per ISO 1996-2 / SNI 8427:2017 guidance).
2. **Reflecting Surfaces**: Position at least **$3.5\text{ m}$** away from vertical reflecting walls, parked vehicles, and solid fences where free-field measurement is intended; if facade mounting is unavoidable, record the exact distance and apply appropriate consultant assessment notes.
3. **Orientation**: Keep the INMP441 acoustic port oriented identically to its calibration geometry (e.g., vertical grazing or 0° normal incidence as recorded in `CalibrationProfile`).
4. **Camera Positioning (Optional Traffic Vision)**: Aim the OV5640 lens toward the roadway ROI so vehicles cross the virtual counting line cleanly without obstructing the microphone acoustic field.

## 3. Meteorological & Environmental Conditions
Record temperature, relative humidity, barometric pressure, and wind speed (via optional environmental sensor or manual Web UI metadata entry; otherwise `ENVIRONMENT_UNVERIFIED` is flagged):
- **Wind speed**: Suspend valid environmental noise measurement if wind speed exceeds **$5\text{ m/s}$** (wind-induced turbulence corrupts low-frequency bands $\le 250\text{ Hz}$).
- **Precipitation**: Do not measure during active rain unless rain noise itself is being studied (and protect electronics).
- **Ambient Floor Check**: Ensure measured levels exceed the INMP441 noise floor ($\approx 33\text{ dBA}$ EIN) by at least **$10\text{ dB}$** ($\ge 43\text{ dBA}$) for linear readings; lower levels raise `BELOW_VALIDATED_RANGE`.

## 4. Sampling Schedule & Stationary Survey Rules
1. **Stationary Intervals**: Remain stationary for each full integration interval (e.g., 1 min, 10 min, 15 min, or 1 h). Restart a clean interval when relocating between survey stations.
2. **SNI 8427:2017 Multi-Period Surveys**: When conducting 24-hour $L_{\text{siang}}$ / $L_{\text{malam}}$ / $L_{\text{SM}}$ or ISO 1996 $L_{\text{den}}$ surveys, verify that interval coverage meets minimum coverage thresholds; partial periods automatically trigger `INSUFFICIENT_DURATION` or `INSUFFICIENT_COVERAGE`.
3. **Soundscape Privacy Grid**: When GPS soundscape mapping is enabled, SUARA requires a fresh GPS fix (age $\le 15\text{ s}$), skips clipped/calibration intervals, and aggregates energy strictly into coarse $0.002^\circ$ ($\approx 222\text{ m}$) grid cells without storing exact raw coordinates in exported soundscape files.

## 5. Post-Survey Verification & Archival
1. Perform a **post-survey $1\text{ kHz}$ calibrator check** and compare against the pre-survey reading (flag if $|\Delta| > 0.5\text{ dB}$).
2. Export the session measurement journal (CSV/JSON), active `CalibrationProfile`, GUM uncertainty summary, quality-flag statistics, and any event WAV clips.
3. Never strip `QualityFlags` or present Mode A (`FACTORY_ESTIMATE`) data as calibrated regulatory evidence.
