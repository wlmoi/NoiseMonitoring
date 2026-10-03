# NoiseMonitoring: incremental compatibility-preserving improvements

All new application code, tests, documentation and development configuration live
in this directory. The original `../Software/`, `../Hardware/` and repository
configuration remain unchanged. Nothing has been deployed to a Pi or flashed to
an ESP32. Copy the **whole New_Software directory**, not just main.py, when
preparing a deployment.

## Architecture

The ESP32-S3 captures microphone audio, handles calibration buttons and measures
battery usage. It sends the original binary frames over USB. On the Pi, four
Python processes read GPS, read audio, calculate weighted Leq and publish results.
The application has console diagnostics and PNG plots; the website is not in
this repository.

```text
edge.cpp -> USB frame reader -> bounded audio queue -> octave analyzer
                                                        |
                                                        v
UART GPS -> locked last-fix state ----------------> MQTT publisher -> local broker
                                                        |
                                                        v
                                                  scheduled PNG plots
```

| Area | Responsibility |
| --- | --- |
| `main.py` | Existing configuration names, legacy callable entry points, audio/analyzer workers and process supervision |
| `edge.cpp` | Original firmware, with one hardware compatibility comment |
| `config/telemetry.py` | Immutable frequency labels and MQTT field order |
| `hardware/frames.py` | Existing USB frame decoding and corrupt-input checks |
| `geolocation/gps.py` | Existing continuous pynmea2 GGA reader, shared fix state and serial cleanup |
| `core/acoustics.py` | Original energy-domain averaging |
| `core/calibration.py`, `tools/calibrate.py` | Fit, independently validate and load optional measured device corrections |
| `config/features.py` | Opt-in calibration and survey recording paths; no existing keys changed |
| `services/soundscape.py` | Fresh-fix, coarse-cell local recording and energy aggregation |
| `services/telemetry.py` | Existing MQTT JSON schema and numeric validation |
| `services/publisher.py` | MQTT and plot lifecycle, with location-free diagnostic messages |
| `ui/plotting.py` | Headless PNG rendering and figure cleanup |
| `ui/soundscape.html`, `.css`, `.js`, `tools/soundscape.py` | Offline acoustic map, filters, spectra and portable HTML export |
| `utils/ring_buffer.py` | Bounded byte buffer with correct overflow handling |
| `octave_filter.py`, `penjumlahan_log.py` | Existing frequency/decibel helpers; formatting only |
| `tests/` | Hardware/configuration contracts and regression coverage |
| `tools/verify.py` | Formatter, linter, tests and compilation runner |

Configuration stays in main.py so existing configuration keys, types and values
continue to work. Hardware pins stay in edge.cpp to avoid disturbing firmware
initialization. The large analyzer and filter bank are intentionally retained
for this first safe increment; measurements and mode transitions are compared
against the original implementation by tests.

## Running and checking

Runtime: Python on Raspberry Pi OS with the existing audio/GPS devices and MQTT
broker. Windows supports development/tests; Linux serial paths remain unchanged.
The source dependencies are documented in requirements.txt. The previous team did
not record versions. Keep the Pi's working environment for initial bench checks;
do not upgrade it to the Windows validation versions just to use this code.

For a fresh development environment with a standard Python installation:

```powershell
cd New_Software
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements-dev.txt
.\.venv\Scripts\python.exe tools/verify.py
```

On the Pi, from this directory and using the existing runtime environment:

```bash
python3 main.py
```

The legacy `main.py` function names/signatures remain available. Production
imports have no new serial connections, worker startups, broker connections or
location requests. Workers still start GPS -> reader -> analyzer -> publisher
with the original startup delays. Ctrl+C requests shutdown; retry waits can now
be interrupted. Unexpected required-worker exits stop the parent with an error
so failures are visible to the operator/service manager. GPS disabled because
pynmea2 is absent remains an allowed configuration.

GPS uses the same UART, baud rate, GGA provider and numeric latitude/longitude
format. Timeouts and no-fix messages retain the last known fix. The accepted
`update_interval` and `read_timeout` arguments remain unused, matching the
original continuous reader. No browser permission flow or watcher exists here.

Coordinates remain in the existing MQTT payload for its consumers. Logs contain
fix availability only. Driver/parser/publisher/plot exceptions are reported with
safe messages and exception types, never raw NMEA, payloads or exception text.
The preserved original Software directory still contains its original logging
behavior; use the new entry point to obtain these fixes.

## Review and compatibility

- [Inspection, ranked issues and implementation plan](docs/IMPLEMENTATION_PLAN.md)
- [Pin comparison, initialization order and wire contract](docs/HARDWARE_COMPATIBILITY.md)
- [Validation results, limitations and manual checks](docs/VALIDATION.md)
- [File inventory and change explanations](docs/CHANGES.md)
- [B400/B500 findings, calibration workflow and soundscape mapping](docs/CALIBRATION_AND_SOUNDSCAPE.md)

## Calibration and mapping

Both additions are disabled by default. There is no historical correction or
sample location enabled in production. A measured, validated profile is required
to apply new corrections; a recording path is required to save coarse survey data.
The original GPS acquisition does not need modem internet access. The existing
remote website may still require internet; its source is outside this repository.

Open `ui/soundscape.html` in Edge or Chrome on Windows, then select a copied survey
JSONL file. It works offline and does not ask for browser location permission.
See the linked calibration/mapping guide for the reference-measurement procedure
and commands. This is the acoustic layer of soundscape mapping; sound-source
recognition and perceptual assessment require additional evidence and design.

No dependencies were upgraded on the Pi. No browser provider, database schema,
MQTT endpoint/topic/QoS, GPIO, filter coefficient, calibration constant or
hardware initialization was changed. No production simulation was added. Existing
zero-valued unused firmware GPS fields and invalid initial GPS state are retained
for protocol compatibility, never substituted for a valid fix.
