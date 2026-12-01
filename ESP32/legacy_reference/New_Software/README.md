# NoiseMonitoring: incremental compatibility-preserving improvements

All new application code, tests, documentation and development configuration live
in this directory. The original `../Software/`, `../Hardware/` and repository
configuration remain unchanged. Nothing has been deployed to a Pi or flashed to
an ESP32. Deploy the **complete application directory**, not just main.py, while
excluding the Windows environment, caches and local data as described below.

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

## Deploying from Windows to the Raspberry Pi

Keep the old Pi application in place. Install this application in a separate
`~/Documents/New_Software` directory, test it, then change the startup service.
Do not delete the old files or copy this code over them. Git may back up source
code without backing up the Pi's installed packages, service settings or local
configuration. Reuse the Pi's existing Python environment; the Windows `.venv`
cannot be used on the Pi. No ESP32 flashing is needed for this deployment.

The commands below use the handover's `alvi@noise.local`, `program_TA.service`
and `~/Documents/venv`. Verify the service's actual settings before using that
environment. The laptop and Pi need a working local network/SSH connection;
internet is not required for the file transfer. If `.local` resolution fails,
use the Pi's actual local IP address in place of `noise.local`.

### 1. Prepare and copy the application

In Windows PowerShell, from the repository directory:

```powershell
cd "C:\Users\Ridwan\Documents\TA Stuff\NoiseMonitoring"
New-Item -ItemType Directory -Force ".\New_Software\.cache\deploy" | Out-Null
& "$env:SystemRoot\System32\tar.exe" -czf ".\New_Software\.cache\deploy\New_Software-2026-10-04.tar.gz" --exclude=.venv --exclude=.cache --exclude=__pycache__ --exclude=.ruff_cache --exclude=.pytest_cache --exclude=runtime --exclude=.env --exclude=".env.*" --exclude="*.pyc" --exclude="*.pyo" --exclude="*.jsonl" --exclude="leq_*.png" New_Software
scp ".\New_Software\.cache\deploy\New_Software-2026-10-04.tar.gz" alvi@noise.local:Documents/
ssh alvi@noise.local
```

The archive excludes development environments, caches, secrets files, generated
plots and recorded surveys. A prepared archive may already exist at that local
path. Archives under `.cache/` are ignored by Git; regenerate one after changing
the source or when deploying from a fresh checkout. The new code itself must be
present in the checkout before packaging it.
The explicit System32 path selects Windows' built-in tar instead of an older
development-tool copy that may appear earlier on PATH. Proceed to SCP only if
archive creation succeeds.

### 2. Extract into its own directory

In the Pi's SSH terminal:

```bash
cd ~/Documents
tar -xzf New_Software-2026-10-04.tar.gz
```

This creates `~/Documents/New_Software` alongside the old application. These
instructions assume that destination does not already contain an installation.
If it does, preserve that installation and use a separate release directory,
adjusting subsequent paths accordingly. Do not merge different releases.

### 3. Inspect the existing startup service

```bash
sudo systemctl show program_TA.service -p ExecStart -p WorkingDirectory -p User
```

Record these settings for the eventual switch and rollback. The handover names
`gps2.py`, which is absent from this repository; the new entry point is
`New_Software/main.py`. Copying files alone does not change the running service.
Check that the deployed old application matches the repository's behavior before
replacing it. If requesting help with the settings, redact any credentials before
sharing their output.

### 4. Stop the old application and test manually

Use the Python environment identified in step 3. The following example uses
the handover's `~/Documents/venv`; substitute the actual environment if different:

```bash
sudo systemctl stop program_TA.service
source ~/Documents/venv/bin/activate
cd ~/Documents/New_Software
unset NOISE_CALIBRATION_PROFILE NOISE_SOUNDSCAPE_FILE
python main.py
```

If stopping the service fails, resolve that before starting another reader.
Run only one monitoring application at a time so they do not compete for the
audio/GPS devices. Keep the working Pi dependency versions initially rather than
installing or upgrading everything from requirements.txt.

Check microphone readings, both calibration buttons and mode transitions, GPS,
battery readings, MQTT delivery and the existing website. The first test has new
calibration corrections and mapping recording disabled. Enable them only after
following the measured-calibration and stationary-survey procedures in
[the calibration and mapping guide](docs/CALIBRATION_AND_SOUNDSCAPE.md).

### 5. Roll back or configure automatic startup

To end the manual test, press **Ctrl+C** and wait for the workers to finish.
As long as the service settings have not been changed, restart the old application
with:

```bash
sudo systemctl start program_TA.service
sudo systemctl status program_TA.service --no-pager
```

After a successful bench test, the service must use the new directory as
`WorkingDirectory` and the new main.py as its `ExecStart` script, retaining its
working Python interpreter, required command arguments, user and other settings.
Use the actual settings from step 3 to prepare a service override; the service
file is not included in this repository, so a universal replacement command is
not provided. Preserve any existing overrides and document the exact change so
it can be undone. Reload systemd and restart the service after applying that
verified change, then check status and logs:

```bash
sudo systemctl daemon-reload
sudo systemctl restart program_TA.service
sudo systemctl status program_TA.service --no-pager
sudo journalctl -u program_TA.service -n 50 --no-pager
```

Once the startup settings have been changed, restarting the service runs the new
application. To roll back then, restore the recorded old startup settings or undo
only the override added for this deployment, reload systemd and restart the service.
Keep the old code and its Python environment until the new deployment is verified.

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
