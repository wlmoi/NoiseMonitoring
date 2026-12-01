# CLAUDE.md

Guidance for AI assistants working in this repository.

## Repository layout

- `Software/`: **noise monitor (EL4090 TA)**. Raspberry Pi app `main.py` (deployed on the Pi as `~/Documents/gps2.py`), ESP32-S3 firmware `edge.cpp`, 1/3-octave helpers, diagnostic tools. Main notes and the current status: **`Software/sekar.md`. Read it first.**
- `New_Software/`: a newer/alternative version of the Pi software (not the one deployed).
- `B200-Traffic-CV/`, `B200/`, `showcase*`, `streamlit_app.py`: traffic computer-vision part and dashboards (separate from the noise monitor).
- `Hardware/`: enclosure designs and component dimensions. `Hardware/Password.txt` and `Hardware/TelegrafConfig.txt` are git-ignored on purpose (credentials, server address). Never commit them or copy their contents into tracked files.

## Noise monitor: system in one paragraph

INMP441 I2S mic → ESP32-S3 (`edge.cpp`: 48 kHz, 32-bit I2S on SCK=GPIO39 / WS=GPIO9 / SD=GPIO15, `ONLY_LEFT`, INMP441 EQ + DC-blocker IIR, calibration multiplier in NVS) → USB CDC `/dev/ttyACM0`, 24 032-byte frames every 125 ms (`0xAA55AA55` + `<II5f>` header + 6000 float32 + `0x55AA55AA`) → Pi `main.py` (serial reader → 1/3-octave Butterworth filter bank, 31 bands 20 Hz–20 kHz → Leq Z/A/C → MQTT) → Telegraf → InfluxDB v2 (bucket `PengukuranKebisingan`) → Grafana dashboard *Noise Monitoring*. Streaming mode publishes 1 value/min, calibration mode 1 value/s.

## Current state (2026-11-23)

- The **INMP441 mic hardware is not working** (exact zeros or random bits on SD). Do not calibrate or interpret levels until `capture_raw.py` / `mic_live.py` show real sound (0% zeros, lag-1 correlation > 0.9, no 2^k spikes). Hardware checklist: `Software/sekar.md`.
- Known software bugs, found and verified with `Software/audit_frequency.py` but **not yet applied**:
  1. `MIC_OFFSET_DB` must be `3.0103` (sine RMS vs. dBFS peak). Every level currently reads 3.01 dB low.
  2. `C_WEIGHTING_CORRECTIONS` is wrong above 1.6 kHz (up to 8.2 dB at 20 kHz). The corrected table is in `sekar.md`.
  3. `OctaveFilterBank.filter_signal_to_leq_bands` resets filter state every second, so low bands read up to 1.5 dB low. The fix (0.5 s history overlap) is in `sekar.md` and was tested.
  4. All-zero seconds are published as LZeq 14.9 dB (10·log10(31)) instead of "no data".
- Pi's `octave_filter.py` clips the downsampling factor at 50, the repo at 500. No measurable difference.
- The ESP32 has calibration multiplier 2.3125 stored. Reset it to 1.0 before calibrating.

## Working on the Pi

- SSH: `alvi@noise.local`, or the Pi's IP when on a phone hotspot (mDNS fails there). Key auth from the laptop. No passwordless sudo.
- The live service is `program_TA.service` (runs `~/Documents/gps2.py`, `Restart=always`). Don't stop or restart it without the user's OK; it feeds the real dashboard.
- To use the serial port without sudo, pause only the service's reader process (`kill -STOP $(fuser /dev/ttyACM0)`) and **always** `kill -CONT` it afterwards. `mic_live.py` does this safely, with a guard process and a single-instance lock.
- Pitfalls hit before:
  - `pgrep -f` / `pkill -f` inside `ssh '…'` match the remote shell itself. Use `fuser` or exact PIDs.
  - Windows PowerShell strips inner double quotes in `ssh "…"` arguments, so `grep -E "a|telegraf"` once ran `telegraf` on the Pi and knocked the real Telegraf off MQTT. Run remote commands from Git Bash, or as scripts on the Pi.
  - The Pi has no RTC: its clock can jump after a reboot until NTP syncs.
- Copy repo files to the Pi with `scp` into `~/NoiseMonitoring/Software` (the Pi has no GitHub access to this private repo).

## Diagnostic tools (`Software/`)

- `capture_raw.py -t 10 -o name [--tone 1000]`: record from the ESP32 and print continuity, zeros, bit flips, correlation, FFT peaks, 1/3-octave levels. Pause the service reader first.
- `mic_live.py` / `mic_live.ps1`: live 0.5 s mic and packet monitor.
- `mic_watch.py`: 5 s status from the service log, no port access.
- `audit_frequency.py`: software-only frequency-chain audit. Run it after any change to the filter bank, weighting or offsets: every band should read 94.0 dB for a 94 dB sine, and the A/C tables should match IEC within 0.1 dB.
- `i2s_slot_test/i2s_slot_test.ino`: ESP32 sketch showing both I2S slots (hardware debugging).

## Conventions

- Python on the Pi: `~/Documents/venv/bin/python3` (numpy, scipy, pyserial, paho-mqtt, matplotlib, pynmea2).
- User-facing script output and reports are in Indonesian. Code comments and `sekar.md` are in English.
- Commits are authored by the user. Do not add AI co-author lines.
