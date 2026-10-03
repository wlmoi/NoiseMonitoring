# Inspection and implementation plan

Baseline: fe54b7f. Inspected all four source files and the archive inventories.
After the user's directory clarification, all changes and validation artifacts
are contained in `New_Software/`; original tracked files remain untouched.
Hardware archives contain CAD/PCB assets, not application source. There is no
AGENTS.md, package manifest, test suite, formatter, linter, type checker, CI,
firmware board configuration, website source, or systemd unit in this checkout.

## Existing architecture

- `Software/edge.cpp`: Arduino C++ on ESP32-S3. I2S microphone acquisition,
  IIR filters, active-low calibration buttons, Preferences/NVS, INA219 battery
  integration and a packed USB CDC binary stream. Entry points: setup/loop.
- `Software/main.py`: Python multiprocessing on Raspberry Pi. Main starts GPS,
  USB reader, octave analyzer and MQTT publisher processes in that order.
  Bounded queues carry audio/results; a locked shared array and timestamp carry
  GPS state. Serial devices, broker, plot files and console logs are side effects.
- GPS is continuously parsed from GGA sentences on `/dev/ttyAMA0` using
  pyserial/pynmea2. It is not a browser Geolocation API. The interval/timeout
  arguments currently do not control the continuous reader; preserve that.
- NumPy/SciPy perform third-octave and A/C/Z-weighted Leq calculations.
  Matplotlib Agg produces PNG files; paho-mqtt publishes QoS 1 JSON to the local
  broker. `octave_filter.py` supplies frequency helpers; `penjumlahan_log.py`
  is an independent decibel helper with an existing command-line demonstration.
- C++ dependencies: Arduino ESP32 core, TinyGPS++, Preferences, Wire,
  Adafruit INA219 and missing `sos-iir-filter.h` implementation. Python runtime
  dependencies are now listed without inventing deployed version pins.

## Issues in severity order

1. High: GPS, publisher and shutdown logs expose precise coordinates.
2. High: partial ring-buffer overflow leaves the head pointing at overwritten
   data; empty-buffer searches can inspect stale bytes.
3. High: malformed GGA quality values can terminate GPS reading, and resources
   are not reliably closed on unexpected failures.
4. Medium: broad queue exceptions hide failures; MQTT publish return codes are
   ignored; a failed plot leaks its figure; parent only monitors the analyzer.
5. Medium: non-finite/malformed audio frames can poison calculations or publish
   invalid numeric values.
6. Medium: an 871-line entry point couples hardware, location, processing,
   publication and presentation; no executable compatibility baseline exists.
7. Low: minute plots are incorrectly titled "30-second" despite 60-second
   averaging; frame-header comment says 24 bytes instead of 28.
8. Deployment uncertainty: missing firmware header/board/core versions and
   service configuration; handover names gps2.py but this repo has main.py.

## Incremental plan, recorded before production edits

1. Snapshot firmware tokens, pins, constants, initialization and Python signatures;
   run baseline compatibility and valid-data tests on the original code.
2. Extract buffer, UART GPS flow, binary decoding, MQTT payload and plotting into
   focused modules. Keep legacy imports, function signatures, configuration
   names/values, protocol, worker startup order and calculations compatible.
3. Fix proven buffering, validation, logging and cleanup defects; keep firmware
   executable tokens unchanged. Add targeted regression tests with test-only
   fixtures and mocks, never production input simulation.
4. Format/lint, execute tests and compile Python. Record unavailable firmware,
   physical hardware and browser checks honestly.

## Compatibility decisions

- Existing location fields in the MQTT payload are a required consumer interface.
  Retain them; remove location from diagnostics. No new client output is added.
- Existing zero-valued firmware location placeholders and no-fix state are
  preserved as protocol behavior, not introduced as simulated coordinates.
- No attempt to enable unused ESP32 GPS pins or infer Pi physical GPIO numbers.
- Keep existing calibration, DSP, battery, mode-switch and plotting schedules.
  Their hardware-dependent semantics need bench verification before redesign.
- Keep the existing initial MQTT connection policy; do not add implicit retries,
  persistence or change the broker/configuration without deployment evidence.
- No browser permission prompts, watchPosition, native permission callbacks or
  secure-context settings exist in this repository. Those checks require the
  separate frontend source and are not claimed as verified.
