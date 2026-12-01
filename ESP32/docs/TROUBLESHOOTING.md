# SUARA Troubleshooting Guide

This guide captures verified root causes and rapid diagnostic actions—including hard-won hardware failure signatures observed during SUARA field testing (`Software/sekar.md`).

## 1. Microphone & I2S Audio Issues

| Symptom | Root Cause | Diagnostic Verification & Fix |
| :--- | :--- | :--- |
| **`zeros_pct = 100%`**, `QualityFlags` shows invalid/dead mic, Web UI reads `--.-` | INMP441 not driving `I2S_SD` (un-soldered headers, broken Dupont wire, wrong L/R slot, or `SCK`/`WS` swapped). | 1. Measure `VDD=3.3V`, `SCK≈1.65V`, `WS≈1.65V`, `L/R=0V` at mic pins.<br>2. Confirm `SCK=GPIO41`, `WS=GPIO1`, `SD=GPIO42` (not swapped!).<br>3. Solder header pins permanently.<br>4. Test moving `L/R` temporarily to `3V3`: if audio appears, left/right slot polarity is inverted—verify `I2S_STD_SLOT_LEFT` in `audio_driver`.<br>5. Swap INMP441 module if clocks and power are valid. |
| **Random full-scale garbage**, `lag1_corr ≈ 0`, `bit_flip_spikes > 0`, 1/3-octave spectrum slopes upward **$+1\text{ dB/band}$** ($57\text{–}81\text{ dB}$) | **Floating `I2S_SD` line** (tri-stated or intermittent wire without pull-down). | Install mandatory **$100\text{ k}\Omega$ resistor from `I2S_SD` (GPIO42) to `GND`**, shorten wires to $\le 15\text{ cm}$, and re-solder all joints. |
| **Levels read ~3 dB off or inconsistent** | Running uncalibrated **Mode A (`FACTORY_ESTIMATE`)** where INMP441 tolerance is $\pm 3\text{ dB}$, or acoustic port obstructed/unsealed. | Confirm no obstruction over INMP441 port; run Mode B (1 kHz IEC 60942 calibrator) and Mode C comparison calibration. |
| **Low-frequency hum / buzzing ticks** when Wi-Fi or camera is active | Conducted power-rail ripple from Wi-Fi TX bursts (350–400 mA) or radiated coupling from OV5640 `XCLK` into I2S wires. | Add **$100\text{ nF} + 10\,\mu\text{F}$** + **$10\,\Omega$ / ferrite bead** on INMP441 `VDD`, add **$470\,\mu\text{F}$** on 5 V input, route I2S wires away from antenna/FPC, or switch to `PRECISION_SLM` mode. |
| **`DIGITAL_CLIPPING` or `ACOUSTIC_OVERLOAD_RISK` flags** | Acoustic level approaching INMP441 AOP ($\approx 120\text{ dB SPL}$) or corrupted calibration gain. | Check `cal status` gain value (reset to Mode A if corrupted); verify environment isn't exceeding INMP441 120 dB SPL physical ceiling. |

## 2. Boot, PSRAM, Power & Storage Issues

| Symptom | Root Cause | Diagnostic Verification & Fix |
| :--- | :--- | :--- |
| **Boot loop / PSRAM init failure / Guru Meditation** | External wire touching Octal PSRAM (`GPIO33–37`), Flash (`GPIO26–32`), or pulling `GPIO45` high; OR `CONFIG_SPIRAM_MODE_OCT` not set. | Disconnect all wires from GPIO26–37 and GPIO45 immediately. Verify `sdkconfig.defaults` has `CONFIG_SPIRAM_MODE_OCT=y` and 16 MiB flash size configured. |
| **Random reboots during Wi-Fi TX + Camera + SD write** | Brownout from weak USB port ($500\text{ mA}$) or high-resistance USB cable. | Use a dedicated **$5.0\text{ V} \ge 2.0\text{ A}$** power supply + short thick USB-C cable + $470\,\mu\text{F}$ bulk cap across 5 V/GND. |
| **MicroSD mount failure / WAV recording drops** | Physical ESP-0100 SD pins differ from provisional `38/39/40`, card not FAT32, or slow card class. | Format card FAT32 (Class 10 / U1+); verify physical ESP-0100 SDMMC pin mapping in `board_config`; test PSRAM short-clip or HTTP stream recording mode. |

## 3. Camera, Vision, Calibration & Telemetry Issues

| Symptom | Root Cause | Diagnostic Verification & Fix |
| :--- | :--- | :--- |
| **`CAMERA_UNAVAILABLE` (HTTP 503 on `/api/camera/frame`)** | OV5640 FPC ribbon unseated/reversed, wrong SCCB/DVP pins, or camera intentionally disabled in `PRECISION_SLM` mode. | Power off, reseat OV5640 FPC firmly, verify operating mode (`status`), and confirm ESP-0100 camera pins in `board_config`. Audio metrology continues uninterrupted. |
| **Calibration Wizard rejects candidate (`FAIL`)** | Training and validation data identical, ambient SNR $< 20\text{ dB}$, stability $> 0.2\text{ dB}$, clipped samples, or holdout $|\text{error}| + U > 3.0\text{ dB}$. | Check `cal status` rejection reason; ensure airtight Mode B adapter seal, quiet room, zero clipping, and genuinely separate holdout measurements inside $45\text{–}110\text{ dB SPL}$. |
| **MQTT `kebisingan/alat1` not receiving packets while Web UI works** | Broker IP/port/auth misconfigured (no longer hardcoded `localhost`), Wi-Fi offline, or audio currently flagged invalid (dead-mic gating). | Check `mqtt status` and `quality status`. Verify broker host/port/credentials in Settings; note invalid dead-mic intervals are intentionally gated off `kebisingan/alat1`. |
| **Resource Governor enters `PRECISION_PROTECTION`** | Sustained memory or CPU pressure (e.g., multiple WebSocket clients + high-FPS vision + SD writes). | Run `resource status`, `heap`, `psram`, `tasks stack`. Core 1 acoustic metrology remains protected; reduce vision FPS or close extra browser tabs to trigger automatic `RECOVERY`. |
| **Web UI shows `DISCONNECTED` or `--.-`** | Browser lost WebSocket `/ws/telemetry` connection or ESP32-S3 audio is settling/invalid. | Check Wi-Fi/SoftAP connection and `http://suara.local/api/status`. Never expect fabricated numbers when disconnected—`--.-` indicates honest unavailable state. |
