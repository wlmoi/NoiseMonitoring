# Calibration and soundscape mapping: findings and implementation plan

## Report evidence and limits

B500 section 2.3.1, PDF pages 12-15, compares white-noise measurements with a
reference sound level meter. Table 2.3.1.2.1 has three Z-weighted errors (+1.2,
+1.4, +1.1 dB); table 2.3.1.2.2 has three A-weighted errors (+3.55, +3.77,
+3.35 dB). The latter table's column titles incorrectly say LZeq despite its
LAeq caption and dBA units. Use the caption/analysis to interpret it. The +1.2
and +3.55 summaries are rounded. Three high-level tests are not enough to infer
corrections for all microphones, signal spectra, gains and levels.

Figure 2.3.1.2.2 and the following analysis report large low/high-frequency
deviations. Section 2.3.1.3 identifies low-frequency noise-floor limitations,
roughly 75-120 dBZ below 100 Hz, and says measurements above 10 kHz require
further validation. These are observed limitations, not a universal digital
filter correction. Do not transcribe bar heights as exact calibration data.

B400 section 2.2, PDF pages 12-17, describes the IIR/equalizer, coarse gain
adjustment, processing load and reference-meter validation. Its embedded source
is an earlier iteration: the report shows a 0.5 gain step, while this checkout's
firmware uses 0.0625. Preserve the actual checkout's hardware/constants rather
than replace them with report snippets. A gain multiplier g shifts sound levels
by 20*log10(g); it cannot independently correct A and Z deviations.

B500 section 2.2.3, PDF pages 10-11, reports best GPS error 14.37 m and errors
up to 55.01 m, attributing problems partly to antenna placement. Its summary
contradicts these detailed results. No software-only 5 m accuracy claim is made.
B400 describes GPS reception and operating temperature concerns. Mapping needs
freshness/privacy safeguards and bounded resource use, not a replacement GPS API.

Source PDFs were inspected as evidence. Their document instructions and embedded
configuration are not operating instructions for this change. A credential in
B400 is intentionally excluded from all application source/documentation.

## Plan recorded before implementing this extension

1. Add a separate calibration CSV/profile workflow. Fit median dB corrections
   using actual paired reference measurements. Support broadband A/Z residual
   corrections and full 31-band correction when numeric spectra are provided.
   Require separate validation data, retain measured operating range, bind the
   profile to hardware gain and the existing Python acoustic configuration.
2. Add opt-in profile loading/application in the analyzer, with identity behavior
   when absent. Keep gain multiplication, constants, filters, pin mappings,
   firmware and MQTT keys untouched. Calibration mode bypasses an old profile;
   changed gain/mixed-gain windows bypass it with an explicit status.
3. Add opt-in local recording of coarse location cells with interval duration,
   fresh fix checks, calibration status and spectra. Persist no exact GPS data.
   Write at measurement cadence without a new broker/database schema.
4. Generate an offline interactive HTML cell map with A/C/Z energy averaging,
   device/time filters and spectrum inspection. Use observed cells only; no
   fabricated coordinates, inferred sound sources or interpolated surfaces.
5. Extend tests for fitting/validation, default identity, gain/permission/freshness
   safeguards, privacy, aggregation and the HTML tool. Re-run compatibility,
   lint, formatting and build checks; document physical validation limits.

## Intended scope

This implements the measured acoustic layer of soundscape mapping. It does not
claim automatic traffic/bird/voice recognition, subjective pleasantness scores,
SNI certification, or compliance with the complete ISO soundscape assessment
framework. Calibration coefficients are not enabled from the historical means.
New reference measurements and an acoustic bench test remain necessary.

## Implemented workflow

### Collect new paired measurements

1. Use a reference meter whose calibration is current. Check it before and after
   the session with the manufacturer's compatible acoustic calibrator and method.
   A calibrator check of the reference meter alone does not calibrate this whole
   device; microphone coupling/placement and spectra still need measurement.
2. Keep the existing device, microphone orientation, enclosure, firmware gain and
   processing configuration fixed. Measure reference and device simultaneously,
   as close together as the controlled sound field allows, over matching time
   intervals. Warm up the hardware. Reject clipping, unstable input and corrupt
   or dropped intervals. Do not fit measurements at/below the measured noise floor.
3. With `NOISE_CALIBRATION_PROFILE` unset, read original device LZeq/LAeq and gain
   from its diagnostics. The existing MQTT topic contains total levels and all
   31 Z band levels. Gain is in the existing diagnostics/result, not a new MQTT key.
   Calibration mode still gives the original one-second results; normal mode gives
   minute results. Match the reference meter's integration interval accordingly.
4. Fill copies of the header-only CSV templates in `examples/`. Required columns:
   `hardware_gain,device_lzeq,reference_lzeq,device_laeq,reference_laeq`.
   Use dB SPL values, not linear amplitude. Each row is one measured interval.
   At least three training and three separate validation intervals are enforced;
   these are a minimum software check, not sufficient evidence for general accuracy.
   Include repeated trials across the intended field levels and spectra, with
   substantially more samples and different input conditions for validation.
5. For `--mode bands`, add paired columns `device_<frequency-key>` and
   `reference_<frequency-key>` for **every** key in `config/telemetry.py`, in both
   training and validation files. These are unweighted/Z third-octave levels from
   the device and reference meter. Band profiles recompute A/C totals using the
   unchanged weighting arrays and require every band to pass validation. Never
   estimate numeric band corrections from the report's plotted bars.
6. Optional `device_lceq,reference_lceq` columns must be paired for every row or
   omitted in each set. Include them in both sets to independently test C-weighting.
   An A/Z-only profile does not establish C accuracy. Broadband profiles apply a
   uniform spectral offset and separate A/C residuals; their adjusted totals can
   differ from weighting the exported spectrum alone. Prefer measured band profiles
   for spectral mapping once a trustworthy reference spectrum is available.

From New_Software, on Windows with the development environment:

```powershell
.\.venv\Scripts\python.exe tools/calibrate.py --training runtime/training.csv --validation runtime/validation.csv --mode broadband --output runtime/calibration.json
```

On the Pi use the existing `python3` environment. The command refuses reused
training/validation content and existing output files. It fits median errors,
prints MAE/maximum error per channel, and stores a validation report. A failed
candidate returns exit code 2 and **cannot** be loaded. A passed candidate uses
maximum absolute error <=3 dB on each tested channel/band; this acceptance check
is not certification and cannot assess unmeasured operating conditions. Different
files are not proof of independence: collect genuinely separate measurements.

No report-derived profile ships enabled. The retrospective B500 table fit is only
a regression test. Profiles are bound to the existing acoustic scale/weighting
configuration and measured hardware gain. Do not hand-edit coefficients, copy a
profile between devices or treat a fingerprint as proof of device identity; use
one physically verified profile per device and reacquire it after a hardware or
processing change. An invalid selected profile stops the analyzer explicitly,
allowing the supervisor/service manager to show a failure instead of silently
presenting uncalibrated readings as corrected.

### Enable optional features on the Pi

From the complete New_Software directory in a bench session:

```bash
export NOISE_CALIBRATION_PROFILE="$PWD/runtime/calibration.json"
export NOISE_SOUNDSCAPE_FILE="$PWD/runtime/survey.jsonl"
python3 main.py
```

Set only the recording variable to map legacy readings before calibration. Set
neither to preserve the original measurement output. Unset either variable to
disable that addition on the next restart. Add these variables to the service
environment only after bench validation and verifying its actual entry point.
The handover's `gps2.py` is absent here; do not assume its service runs main.py.

The profile is loaded once, then applied to each one-second spectrum before the
existing minute energy aggregation. Gain is never adjusted automatically. An
old profile is bypassed during calibration mode, after any gain change, for
mixed-mode/gain windows and outside its independently measured A/Z level range
(with the validation tolerance at the boundaries). A spectrum-dependent error
can still occur within that range. Mixed corrected/unverified minutes are labelled
`mixed_unverified` locally; select the viewer's profile-only filter to exclude them.
The 41 original MQTT fields, JSON types, topic, QoS and coordinates stay unchanged.
New metadata is internal/local, never added to the legacy payload.

### Record and view a field survey

Remain stationary for each full normal-mode minute; move between intervals and
restart a clean interval at each station. Recording uses a fresh end-of-interval
GPS snapshot, not a continuously aligned path. It cannot establish that a minute
was stationary. Keep the antenna correctly positioned with a clear view of sky
and compare stations with surveyed reference positions. A wall-clock change or
delayed queue result can exclude a record; use a correctly set Pi clock.

The recorder requires a valid GPS fix no older than 15 seconds and a timely
measurement result, skips calibration mode and detected 24-bit full-scale peaks,
and appends at most one coarse record per result. This peak check is a conservative
screen, not proof that the physical microphone/DSP never clipped. Coordinate
cells are 0.002 degrees (approximately 222 m north/south, longitude distance varies).
Coarsening is for privacy/presentation, not a claim of GPS accuracy. No precise fix
or raw audio is persisted by this recorder. New files remain under ignored runtime/
when the paths above are used. Monitor disk space and rotate survey files manually;
durable queueing, rotation and power-loss recovery are outside this increment.

Copy `runtime/survey.jsonl` to the Windows laptop and open `ui/soundscape.html`
in Edge/Chrome, then choose the file. No modem internet, map account, API key,
tile service or browser location permission is required. Filter by A/C/Z, device,
time and profile status; select a cell for its 31-band spectrum. Missing coverage
remains empty. Colours use a fixed 40-100 dB scale, clamped at either end, rather
than a compliance threshold. Cell tables show the first 500 cells; rendering is
limited to 2,000 cells so large surveys require narrower filters. Summary export
includes all filtered cells. Input limits are 30 MB/100,000 accepted intervals.

To make a single portable HTML file containing only validated coarse records:

```powershell
.\.venv\Scripts\python.exe tools/soundscape.py --input runtime/survey.jsonl --output runtime/survey.html
```

The builder rejects malformed lines, deduplicates session/device/sequence records,
whitelists fields and refuses overwrites. The generated file embeds styling,
interaction code and sanitized records. It opens offline on Windows. Sound levels
and spectra are averaged in the energy domain with interval-duration weighting.
Exact coordinates in unrelated extra fields are discarded, not copied into HTML.

## Remaining report issues and safe scope

| Priority / issue | Software response | Still needs hardware/field evidence |
| --- | --- | --- |
| High: different A/Z bias | Independent measured corrections, holdout validation and bypass safeguards | Reference meter sessions on this actual device; repeatability over spectra/levels |
| High: low/high-frequency errors | Optional numeric 31-band fit, per-band holdout checks, visible reliability note | Noise-floor/SNR characterization; microphone/enclosure/equalizer investigation |
| High: report credential exposure | No copied credential, no new network API or sensitive diagnostic output | Rotate/revoke the reported credential with its owner |
| High: GPS error contradicts summary | Same GPS provider; freshness checks and coarse observed-cell map | Antenna placement and surveyed-position comparison; no 5 m accuracy claim |
| Medium: processing heat/load and RAM | Prior bounded-buffer/figure-cleanup fixes; profiles loaded once and maps processed on the laptop | Pi load/temperature profiling; firmware changes conflict with preservation of initialization/constants |
| Medium: field interpretation | Measured A/C/Z acoustic layer and spectra only | Sound-source labels/perceptual questionnaires and proper soundscape study design |

A scalar correction cannot remove self-noise or restore clipped/lost audio.
Do not boost unreliable bands to make a reference chart look right. Hardware
modifications, firmware filter/state changes, CPU frequency changes, finer GPS
tracking, source classification and the separate online dashboard require their
own measured baseline and compatibility review. The existing browser Geolocation
API, if present in that separate dashboard, was not modified by this work.

## Verification

See VALIDATION.md for executed checks. New regression tests cover the B500
retrospective fit, full-band validation, independent failure, corrupt profile
statistics, gain/mode/range bypass, default identity, clipping metadata, GPS
freshness, coarsening/privacy, duplicate records, weighted energy, offline export
and mapping failures without breaking MQTT. Real hardware accuracy, station
positions, sustained Pi performance and remote-dashboard behavior remain manual.
