# Validation report

Validated on 3 October 2026 on Windows with Python 3.12.14, in an isolated local
environment under `New_Software/.venv`. No Pi packages, OS settings, deployed
services or firmware were modified. No live location data was collected.

## Executed checks

The initial **9 baseline tests passed before production refactoring**. The final
verification command was run from New_Software:

```powershell
.\.venv\Scripts\python.exe tools/verify.py
```

| Check | Result |
| --- | --- |
| Ruff formatting | Applied, then check passed for 39 Python files |
| Ruff lint | Passed; no findings |
| Regression tests | 75 passed; Python warnings treated as errors |
| JavaScript | Node syntax check and viewer regression checks passed |
| Python build equivalent | compileall passed for application, modules, tests and verification tool |
| Static type checking | Not run: no existing checker, annotations policy or type configuration |
| ESP32 firmware build | Not run: no Arduino CLI/PlatformIO toolchain, board configuration or bundled sos-iir-filter.h implementation |
| Pin compatibility | All 9 declarations match; entire firmware executable token hash matches baseline |
| Hardware initialization | Exact initialization and runtime tokens preserved, including ordering |
| Legacy Python compatibility | 39 configuration expressions and 25 callable signatures match baseline |
| Hardware archives/spreadsheet | SHA-256 hashes unchanged |
| Original tracked source/configuration | git diff --exit-code passed; all deliverables are new files under New_Software |
| UI plot | Actual PNG rendered and visually inspected; no clipping observed in the test figure |
| Sensitive-output checks | Source inspection, logging AST guard and runtime GPS/error/publisher tests passed for the improved code |

The Python compile check is a syntax/bytecode check, not a firmware build or proof
that hardware operates correctly. No existing test or build commands were found
in the original repository. The new verification script does not claim a firmware
build or type check passed.

## Coverage and practical limits

- Buffer: randomized operations against a bounded byte-sequence reference,
  partial overflow, wraparound, stale search and invalid bounds.
- USB: original frame size/markers/offsets, sample values, fragmentation and junk
  resynchronization, corrupt metadata, queue overflow, close and cancelled retry.
- GPS: actual pynmea2 parsing of synthetic test-only GGA sentences, accepted fixes,
  no-fix state, read timeout, malformed quality/coordinates/checksum, unrelated
  sentences, permission/missing-device failure, unsupported dependency, reconnect,
  unexpected failure and serial cleanup. Last-fix retention and continuous read
  configuration are preserved. Logs are checked for coordinate/raw-NMEA leakage.
- MQTT: existing JSON field order and numeric coordinates, topic/QoS, no-fix
  payload, invalid input, status-code failures, sanitized exception output,
  cleanup after connection or queue failure, Paho 1.x/2.x construction branches.
- Calculations: real DSP output compared exactly with the original on a test
  signal. Second/minute results, mode transitions and queue-full policy compared
  against original behavior. Aggregation comparisons use a deterministic filter
  fixture to isolate that logic; the separate DSP comparison uses real filters.
- Lifecycle: startup ordering/delays, partial startup cleanup, required-worker
  failure, termination/reaping and queue close. A real Windows spawned process
  runs the legacy GPS entry point pre-cancelled, proving import/serialization
  compatibility without opening a serial device.
- Presentation: schedule deduplication, minute-duration title, unchanged filename,
  failed-save cleanup and actual PNG rendering.

Serial and MQTT integration tests use test-only substitutes. They do not prove
physical serial timing, driver behavior, a live GPS fix, broker delivery or remote
dashboard compatibility. The Paho 1.x branch is tested with an interface fixture;
the installed package used for validation is Paho 2.1.0.

Browser geolocation permission granted/denied, browser timeout/unavailable,
unsupported-browser handling and watchPosition cleanup are **not applicable to
the source present here**. Neither the original application nor the new offline
viewer uses navigator.geolocation, a native geolocation package, a browser
permission callback or a location watcher. UART access
permission failure and serial cleanup are tested, but are not presented as
browser permission/watcher tests. The separate website remains unverified.

## Validation environment versions

These describe the isolated Windows test environment, not a dependency upgrade
recommendation for the Pi:

| Package | Version |
| --- | --- |
| NumPy | 2.5.3 |
| SciPy | 1.18.1 |
| Matplotlib | 3.11.2 |
| pyserial | 3.5 |
| paho-mqtt | 2.1.0 |
| pynmea2 | 1.19.0 |
| Ruff | 0.16.10 |

## Manual checks before deployment

1. Record the working Pi Python/package versions and actual service ExecStart,
   WorkingDirectory and environment. The handover calls its file gps2.py, which
   is absent here; reconcile that difference before switching the service.
2. Use the complete New_Software directory in a bench session with the existing
   Pi environment. Check GPS fix acquisition, no-fix retention, UART permissions,
   and absence of precise coordinates/NMEA in its logs.
3. Check microphone values against the original with known acoustic input, both
   calibration buttons and mode transitions. Check battery readings and hardware
   disconnection/reconnection. No firmware flash is required by these Python fixes.
4. Verify the local broker receives the same field names/types, frequency order,
   coordinates and QoS behavior, and that the existing website consumes them.
5. Check Ctrl+C/service stop under normal load and under full queues, USB loss
   and broker outage. Existing five-second per-worker joins and fallback
   termination remain bounded, but driver behavior requires a hardware test.
6. Obtain the actual filter source/header, board definition and ESP32 core/library
   versions before attempting a reproducible firmware compile.

## Outside this safe scope

- Recover the separate frontend source and test its working Geolocation API
  permission callbacks, timeouts and watcher cleanup there.
- Establish reproducible Pi/firmware dependency versions and CI after identifying
  the deployed versions; do not guess versions from this Windows environment.
- Review initial MQTT failure recovery, durable offline buffering, authenticated
  transport and stale-fix expiration with downstream consumers. These require
  explicit decisions about delivery/location semantics and deployment configuration.
- Consider further analyzer extraction after device-level characterization of
  mode changes and filter timing. Firmware short reads, battery math, calibration
  button timing and existing unused ESP32 GPS declarations need bench evidence
  before behavior changes.

Existing compatibility constraints deliberately preserve the MQTT location
fields and original no-fix/unused firmware zeros. Removing those would change
consumers or the wire format. Location is removed from improved diagnostics;
the untouched original Software directory retains its previous logging behavior.

## Calibration and offline-map validation

The 23 added Python tests and JavaScript regression checks use test-only data.
They verify measured fitting, separate A/Z errors, 31-band holdout failure,
C-reference validation, malformed/failed profile rejection, gain/mode/range
bypass, unchanged default analyzer output, clipping metadata, fresh GPS snapshots,
privacy and duplicate handling, duration-weighted energy, sanitized portable
HTML and MQTT continuity after mapping failure. Original 52 tests still pass.

Browser checks used the Codex in-app Chromium browser with an isolated generated
survey explicitly headed **TEST DATA**. Verified the empty production viewer,
three accepted test intervals in two observed cells, 57.0 dBA energy averaging,
profile-only and A/Z selectors, cell inspection and 31-band spectrum, zoom,
device selection and return to an empty filtered state. The SVG hidden-state
bug was caught and fixed during this check; a DOM regression test now covers it.
No physical GPS coordinates or field measurements were used. The viewer fits
the narrow browser panel with stacked controls; wide-screen and other-browser
field checks are recommended. Actual file selection/export and sustained large
survey performance should also be checked on the user's Windows browser.

Calibration corrections have not been physically measured or enabled. Report
means are diagnostic evidence, not deployed coefficients. Neither the tests nor
a successful CSV validation prove acoustic certification or actual GPS accuracy.
Use CALIBRATION_AND_SOUNDSCAPE.md for the reference-meter and stationary-survey
procedure, limits, feature environment variables and offline commands.
