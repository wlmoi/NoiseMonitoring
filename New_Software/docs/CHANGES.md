# Change inventory

Every deliverable is a new file under `New_Software/`. No previously tracked file
was modified, moved or deleted. In the list below, "adapted" describes differences
between a new copy and its corresponding preserved `Software/` source.

## Adapted copies

- `main.py`: keeps original constants/signatures and measurement logic; delegates
  extracted responsibilities, validates frames, distinguishes queue-full/empty
  from other failures, sanitizes diagnostics, interrupts retry waits, supervises
  all required workers and cleans up partially started processes/queues.
- `edge.cpp`: adds only the critical hardware-mapping comment. All executable
  tokens, constants, declarations, initialization and runtime behavior are exact.
- `octave_filter.py`, `penjumlahan_log.py`: formatter-only copies. Existing demo
  code in the latter remains guarded by `if __name__ == "__main__"`.

## New modules

- `config/__init__.py`, `config/telemetry.py`: documented package plus immutable
  original frequency metadata. Tests compare it with the old publisher.
- `hardware/__init__.py`, `hardware/frames.py`: validated original frame decoder;
  rejects malformed/non-finite audio and metadata. Keeps zero calibration -> 1
  and NaN battery -> 0 fallbacks; also normalizes infinite battery values. Uses
  NumPy's offset-based read to avoid the old intermediate sample-bytes slice.
- `geolocation/__init__.py`, `geolocation/gps.py`: extracted UART/GGA provider and
  shared state; invalid fixes cannot kill the reader, retries are cancellable,
  serial resources close in finally, precise coordinates never enter logs.
- `core/__init__.py`, `core/acoustics.py`: original Leq average, unchanged math.
- `services/__init__.py`, `services/telemetry.py`, `services/publisher.py`: exact
  payload fields/order and QoS; numeric checks; observes publish status; reliable
  client cleanup even after connection/queue errors. Uses the supported callback
  API on Paho 2.x and retains Paho 1.x construction. No callbacks are added and no
  protocol defaults change. Initial broker-connect retry policy stays unchanged.
- `ui/__init__.py`, `ui/plotting.py`: preserves scheduling, filenames, labels,
  colors and chart values; closes failed figures and correctly calls a minute
  plot "60-second" using the existing duration constant.
- `utils/__init__.py`, `utils/ring_buffer.py`: fixes head advancement on overflow
  and stale data searches, with explicit bounds checks.

## New validation and documentation

- `tests/fixtures/compatibility_baseline.json`: pre-refactor firmware token hash,
  all pins, original configuration expressions/signatures and hardware asset hashes.
- `tests/_support.py`: test-only serial/queue/event and measurement fixtures.
- `tests/test_compatibility.py`: pin/firmware/constants/signatures/assets, schema
  metadata and production-log guards.
- `tests/test_buffer_frames.py`: randomized buffer model and USB protocol/reader
  corruption, fragmentation, overflow, reconnection/cancellation tests.
- `tests/test_gps.py`: real NMEA parsing with test-only sentences; fixes, no-fix,
  malformed input, timeout, permission failure, unavailable dependency,
  cancellation, reconnect, cleanup and sensitive-output checks.
- `tests/test_publisher_plotting.py`: MQTT schema/QoS, failure handling, client
  cleanup, plot scheduling, actual PNG rendering and figure cleanup.
- `tests/test_analysis_lifecycle.py`: original-vs-new DSP/aggregation comparisons,
  mode changes, bounded queue policy, startup and supervision checks.
- `tests/test_spawn.py`: real multiprocessing spawn with a pre-cancelled GPS
  worker, exercising imports/entry-point serialization without opening hardware.
- `tools/verify.py`: repeatable development checks.
- `.gitignore`: local environment, caches, generated plots and .env exclusions.
- `pyproject.toml`: Ruff formatter/linter configuration; no production build change.
- `requirements.txt`, `requirements-dev.txt`: existing runtime imports plus Ruff
  for development. No deployed dependency versions are assumed or upgraded.
- `README.md`, `docs/IMPLEMENTATION_PLAN.md`, `docs/HARDWARE_COMPATIBILITY.md`,
  `docs/CHANGES.md`, `docs/VALIDATION.md`: architecture, plan, contracts, changes,
  validation evidence and follow-up scope.

Ignored `.venv/` and `.cache/` directories contain only this machine's validation
environment and generated verification artifacts; they are not deployment files.

## B400/B500 calibration and mapping extension

Created: `config/features.py`, `core/calibration.py`, `services/soundscape.py`,
`tools/calibrate.py`, `tools/soundscape.py`, `ui/soundscape.html`,
`ui/soundscape.css`, `ui/soundscape.js`, `tests/test_calibration.py`,
`tests/test_soundscape.py`, `tests/test_soundscape.js`, header-only
`examples/calibration_training.csv`, `examples/calibration_validation.csv`, and
`docs/CALIBRATION_AND_SOUNDSCAPE.md`.

Updated within New_Software: `main.py` (optional profile application and internal
survey metadata), `services/publisher.py` (optional local recorder that cannot
interrupt MQTT on failure), `tools/verify.py` (feature-isolated tests and optional
Node checks), `.gitignore` (runtime profiles/surveys), README and compatibility,
validation and change documentation. No existing files outside this directory were
edited, moved or deleted. Dependencies and hardware remain unchanged.

Profiles use median measured errors and independent reference validation. Band
profiles must pass each of 31 bands as well as A/Z totals. The loader rejects
failed, malformed or incompatible profiles. Runtime bypasses gain/mode changes
and levels outside the validated range. The default calculation remains exact.

The recorder excludes stale/future/invalid fixes, calibration-mode and potentially
clipped intervals, coarsens location before disk writes, and records no audio.
The viewer uses duration-weighted acoustic energy, real observed cells, bounded
file/record/drawing limits, safe DOM text, local filters and portable HTML export.
All sample measurements used for validation are test-only, under tests or ignored
cache; no field measurements or actual calibration profile have been created.
