# Frequency audit: noise monitor (dev_001)

*2026-11-23. Audit of the full chain INMP441 → ESP32-S3 → Pi (`main.py` / `gps2.py`) → MQTT → InfluxDB → Grafana.*

## Current status (2026-11-23, 16:40)

- **The mic is not working.** After several rewirings the ESP32 receives either exact zeros (`NO DATA`) or random bits (`GARBAGE`). Real sound (`LIVE`) has not been seen, apart from a few seconds at 15:30. Everything else checks out: ESP32 → USB → Pi packets are healthy (125 ms intervals, no corrupt frames), and so are the Pi software, MQTT, InfluxDB and Grafana.
- **Next step:** the hardware checklist below, starting with step 1 (are the header pins soldered?) and step 5 (L/R → 3V3 test).
- **Not done yet (blocked by the mic):** frequency-response test with real tones, calibration against an SLM.
- **Software fixes found but not yet applied to `main.py` / the Pi:** findings 1–3 and 5 (offset +3.01 dB, C-weighting table, low-band filter reset, "no data" shown as 14.9 dB). Apply them once the mic works, then re-run `audit_frequency.py`.
- The Pi rebooted several times and dropped off the network during testing. Check its power supply if this happens without anyone unplugging it.

### Timeline (2026-11-23)

| Time | Event |
|---|---|
| 14:04–14:34 | Service running; signal alternates between full-scale garbage, 2^k bit-flip spikes and zeros. Grafana spectrum rises +1 dB/band (= white noise). |
| 14:34–15:05 | Exact zeros. |
| 15:08–15:20 | After rewiring #1: short garbage bursts, mostly zeros (capture: corr −0.005, 18.5% zeros, 7214 spikes). |
| 15:29, 15:36, 15:51, 16:02 | Pi reboots / network drops. |
| 15:30:41 | Only plausible real signal seen (rms ≈ 230 raw, quiet room). |
| 16:03–16:05 | Live monitor: alternating `GARBAGE` (corr ≈ 0, 22–113 flips) and `NO DATA`. |
| 16:10–16:40 | `NO DATA` only (DC-blocker tail decaying 5.2 dB per 0.5 s = input exactly 0). |

## Summary

| # | Finding | Effect | Status |
|---|---|---|---|
| 0 | **Mic connection still intermittent** | Most seconds are exact zeros, the rest is random bits (white noise). Nothing downstream can be trusted. | **Blocker**, hardware |
| 1 | `MIC_OFFSET_DB = 0.0` should be `3.0103` | Every level reads **3.0 dB too low** | Bug, 1-line fix |
| 2 | C-weighting table wrong above 1.6 kHz | LCeq too high for high-frequency sound, by up to **8.2 dB** at 20 kHz | Bug, table fix |
| 3 | Filter bank restarts from zero every second | Low bands read low: **−1.5 dB at 20 Hz**, −0.9 at 31.5 Hz, −0.4 at 63 Hz | Bug, fix tested |
| 4 | Calib multiplier stored in ESP32 = **2.3125** (+7.3 dB) | Was set while the mic was broken, so it calibrates garbage | Reset to 1.0, recalibrate |
| 5 | All-zero seconds are published as **LZeq 14.9 dB / LAeq 11.9 dB** | Looks like a very quiet room, but actually means "no data" | Should publish nothing or flag it |
| 6 | ESP32 I2S DMA buffer (8×512 = 85 ms) is shorter than a frame (125 ms), CPU at 80 MHz | Risk of lost samples when the loop stalls | Firmware hardening |

Checked and fine: the A-weighting table (within 0.1 dB of IEC 61672-1), 1/3-octave centre frequencies and band separation, the ESP32 INMP441 EQ, the frame format (28-byte header + 6000 float32 + end marker), and the MQTT → InfluxDB → Grafana path.

---

## 0. The mic (do this first)

What the data shows (`capture_raw.py`, app log, Grafana):

- **Exact zeros** for long stretches. Real mic self-noise is never exactly 0: for the INMP441 it is about 33 dBA, roughly 370 raw RMS.
- In between, **random data**: lag-1 correlation ≈ 0 (real sound ≈ 0.99), bits 4–23 are each 1 about 50% of the time, and thousands of single-sample spikes of exactly 2^k.
- Two short stretches looked like a real quiet room (rms ≈ 230 raw at 15:30:41), so the module *can* work.

This is what a **floating SD line** looks like: the mic is not driving the data pin, and the ESP32 reads whatever noise is on the wire. Random bits have a flat spectrum, which in 1/3-octave bands rises +1 dB per band. That is exactly the earlier Grafana shape (57 → 81 dB with no peak at 1 kHz). The audit reproduces it: simulated white noise gives a slope of +1.04 dB/band.

Checks, measured **at the mic pins**:

1. VDD–GND = 3.3 V, steady.
2. SCK (GPIO39) and WS (GPIO9) read about 1.6 V DC on a multimeter (a running clock averages half the supply). 0 V or 3.3 V means no clock.
3. L/R soldered to GND, not just touching.
4. **100 kΩ from SD to GND** (recommended in the INMP441 datasheet). A mic that isn't driving SD then gives clean zeros instead of random noise, and the garbage disappears from Grafana.
5. Short I2S wires (about 20 cm or less) and a common GND between ESP32 and mic.
6. If 1–3 are fine and it still fails, replace the module.

It's working when `capture_raw.py` shows: **zeros 0%, 2^k spikes 0, lag-1 correlation > 0.9**, stable over several captures.

The Pi also rebooted twice during testing (15:29 and 15:36). Undervoltage was not flagged (`throttled=0x0`), so this was most likely unplugging during rewiring. If it happens on its own, check the power supply.

### Hardware troubleshooting checklist (mic "connected" but `NO DATA`)

How to read `NO DATA` in `mic_live`: if `rms` drops by exactly **5.2 dB every line** (for example −845 → −850 → −855 dBFS) at `f 16 Hz` and `corr 1.00`, that's the ESP32 DC-blocker (pole 0.999975) decaying: 20·log10(0.999975^24000) = −5.2 dB per 0.5 s. The I2S input is **exactly 0**. The mic is not putting data on SD in the slot the firmware reads.

Work through the steps in order. Keep `mic_live.ps1` open, since every change shows up within 0.5 s.

| # | Check | How | Expected | If not |
|---|---|---|---|---|
| 1 | **Header pins soldered on the INMP441 board** | Look at the module: the 6 pins must be soldered, not just pushed through | Shiny solder cone on every pin | Solder them. This is the most common cause of "works sometimes". |
| 2 | **Wiring map** | Follow each wire end to end | VDD→**3V3** (not 5V), GND→GND, **SCK→GPIO39**, **WS→GPIO9**, **SD→GPIO15**, **L/R→GND** | Fix it. SCK and WS swapped is a common mistake (both read 1.6 V, so a multimeter can't tell them apart). |
| 3 | **Continuity** (power off) | Multimeter beep mode from the mic pin to the ESP32 pin, while wiggling the wire | Beep stays steady | Replace the jumper wire. Dupont wires often break inside. |
| 4 | **Voltages** (ESP32 running) | At the mic pins, to GND | VDD 3.2–3.4 V, SCK ≈ 1.6 V, WS ≈ 1.6 V, L/R 0 V | VDD low: power or wire. SCK/WS at 0 or 3.3 V: the clock isn't reaching the mic (wire, pin, or firmware not running). |
| 5 | **L/R swap test** (no firmware change) | Move L/R from GND to **3V3** | If `mic_live` turns **LIVE**, the mic works and the firmware reads the wrong slot | Either keep L/R on 3V3, or change `.channel_format` in `edge.cpp` (`ONLY_LEFT` ↔ `ONLY_RIGHT`). The ESP32 legacy I2S driver is known to swap left/right on some chips and IDF versions. |
| 6 | **Slot test sketch** | Plug the ESP32 into the laptop, upload `Software/i2s_slot_test/i2s_slot_test.ino`, Serial Monitor at 115200 | One slot `AUDIO` (corr > 0.9, changes when you clap), the other `ZERO` | Both `ZERO`: the mic is not driving SD (go back to steps 1–4, then 7). One `RANDOM BITS`: SD floating, so add **100 kΩ SD→GND**. Driver error printed: firmware/config problem. |
| 7 | **Swap the module** | Use another INMP441 with the same wiring | `LIVE` | If a new module still fails with steps 1–4 correct, suspect the ESP32 pin: move SD to another free GPIO and update `I2S_SD`. |

After step 6, re-upload the normal firmware (`edge.cpp` + `sos-iir-filter.h`) and plug the ESP32 back into the Pi.

---

## 1. `MIC_OFFSET_DB` should be 3.0103

The INMP441 sensitivity of −26 dBFS at 94 dB SPL is defined for a sine whose **peak** is −26 dBFS. `main.py` compares the signal's **RMS** against `MIC_REF_AMPL`, which is a peak value. For a sine, RMS = peak / √2, so every reading is 3.01 dB low. This is exactly why the original ESP32 SLM code (ikostoski/esp32-i2s-slm) sets `MIC_OFFSET_DB 3.0103 // sine-wave RMS vs. dBFS`. The comment "2-channel correction" in `main.py` is a misreading of that.

Audit result: a simulated 94 dB SPL sine reads **91.0 dB in every band**.

```python
MIC_OFFSET_DB      = 3.0103       # sine RMS vs. dBFS (peak) — INMP441 datasheet convention
```

## 2. C-weighting table

Compared with the IEC 61672-1 formula, the table is shifted at high frequencies:

| Band (Hz) | 1600 | 2000 | 2500 | 3150 | 4000 | 5000 | 6300 | 8000 | 10k | 12.5k | 16k | 20k |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| main.py | 0.0 | 0.0 | 0.0 | 0.0 | −0.1 | −0.2 | −0.3 | −0.5 | −0.8 | −1.3 | −2.0 | −3.0 |
| IEC | −0.1 | −0.2 | −0.3 | −0.5 | −0.8 | −1.3 | −2.0 | −3.0 | −4.4 | −6.2 | −8.5 | −11.2 |

Corrected table (31 bands, 20 Hz–20 kHz):

```python
C_WEIGHTING_CORRECTIONS = np.array([
    -6.2, -4.4, -3.0, -2.0, -1.3, -0.8, -0.5, -0.3, -0.2, -0.1,
     0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0, -0.1,
    -0.2, -0.3, -0.5, -0.8, -1.3, -2.0, -3.0, -4.4, -6.2, -8.5, -11.2
])
```

The A table is correct.

## 3. Low bands read low (filter reset every second)

`filter_signal_to_leq_bands()` filters each 1-second block from a zero state. The low bands are 6th-order Butterworth filters on heavily downsampled signals (factor up to 500, so the 20 Hz band has only 96 samples per second). Their start-up transient eats part of each second.

| Band | 20 | 25 | 31.5 | 40 | 63 | 100 | 200 | ≥1k |
|---|---|---|---|---|---|---|---|---|
| Now (should be 91.0*) | 89.52 | 89.83 | 90.10 | 90.35 | 90.59 | 90.73 | 90.86 | 90.97–91.00 |
| With fix | 91.04 | 90.98 | 91.03 | 91.00 | 90.99 | 90.99 | 91.00 | 91.00 |

\*91.0 because of finding 1; it becomes 94.0 once that's fixed.

Fix (tested on the Pi): keep the last 0.5 s of signal, filter it together with the new second, and measure only the new second. The cost is about 209 ms instead of 179 ms of CPU per second, which is fine.

```python
class OctaveFilterBank:
    HISTORY_S = 0.5   # warm-up signal carried over from the previous second

    def __init__(self, fs, fraction, order, limits):
        ...                      # unchanged
        self.fs    = fs
        self._hist = None

    def filter_signal_to_leq_bands(self, x):
        n_hist = int(self.HISTORY_S * self.fs)
        xx = x if self._hist is None else np.concatenate([self._hist, x])
        self._hist = np.asarray(x[-n_hist:], dtype=np.float64).copy()
        skip = len(xx) - len(x)

        leq_bands = np.zeros(len(self.freq))
        for idx, (sos, down) in enumerate(zip(self.sos_filters, self._resample_factors)):
            sd  = signal.resample_poly(xx, up=1, down=down) if down > 1 else xx
            y   = signal.sosfilt(sos, sd)[int(round(skip / down)):]
            rms = np.sqrt(np.mean(y ** 2))
            leq_bands[idx] = (MIC_OFFSET_DB + MIC_REF_DB + 20 * np.log10(rms / MIC_REF_AMPL)
                              if rms > 1e-10 else 0.0)
        return leq_bands
```

The downsampling cap (500 in the repo, 50 on the Pi's `octave_filter.py`) makes no measurable difference (≤0.02 dB), so either value is fine.

## 4. Calibration multiplier 2.3125

The ESP32 has 2.3125 stored in NVS (+7.3 dB). It was set while the mic was sending garbage, and it partly hides finding 1. Once the mic is fixed and findings 1–3 are deployed:

1. Reset the multiplier to 1.0. In calibration mode each DOWN press is −0.0625, so that's 21 presses from 2.3125.
2. Calibrate against a reference SLM or a 94 dB/1 kHz calibrator (procedure below).
3. If the remaining difference is small (< 1 dB), put it in `MIC_OFFSET_DB` rather than the multiplier: the button step is about 0.5 dB near 1.0.

## 5. "No data" looks like a quiet room

When every sample is 0, each band is set to 0.0 dB, and the total becomes 10·log10(31) = **14.9 dB** (LAeq 11.9). That's the flat 14.9 seen in Grafana. Suggested fix in the analyzer: if `rms_raw == 0` for the whole second, skip publishing (or publish a `mic_ok=0` field), and log a warning. A Grafana panel on `mic_ok` would then make a dead mic obvious.

## 6. Firmware hardening (`edge.cpp`)

- `.dma_buf_count = 16, .dma_buf_len = 1024` (about 340 ms of buffer instead of 85 ms).
- Remove `setCpuFrequencyMhz(80);`: the IIR filters plus a 24 KB USB write per frame have little margin at 80 MHz.
- `.use_apll = true`: the ESP32-S3 has no APLL. Check that `i2s_driver_install()` returns `ESP_OK` (the return value is currently ignored) and print it over serial once at boot.
- The ambient capture at 15:3x showed one frame interval of 237 ms (ideal 125). It may have been the capture start, but it's worth rechecking after the mic fix.

---

## Frequency test with real sound (after the mic is fixed)

1. Put the device in **calibration mode** (hold both buttons 2 s) so data comes every second.
2. Speaker 30–50 cm from the mic, quiet room, stable volume.
3. For each tone, capture 10 s on the Pi. Pause the live reader first so the capture gets the port:

   ```bash
   cd ~/NoiseMonitoring/Software
   R=$(fuser /dev/ttyACM0 2>/dev/null); kill -STOP $R
   for f in 125 250 500 1000 2000 4000 8000; do
       read -p "Play $f Hz, then Enter"
       ~/Documents/venv/bin/python3 capture_raw.py -t 10 --tone $f -o tone_$f
   done
   kill -CONT $R
   ```

4. Pass for each tone: `nada uji jelas` with the test band ≥ 20 dB above its neighbours, 0% zeros, no 2^k spikes, and the FFT peak at the tone frequency.
5. Then calibrate at 1 kHz against the SLM (multiplier back to 1.0 first), and check 2–3 other levels and frequencies.

## Tools in `Software/`

- `capture_raw.py`: records directly from the ESP32 and checks continuity, zeros, bit errors, correlation, spectrum and the test-tone band (committed and pushed).
- `audit_frequency.py`: this audit, with no mic needed. Run it on the Pi after changing `main.py` to confirm every band reads 94.0 dB and both weighting tables match IEC.
- `mic_watch.py`: mic state every 5 s from the app's log. Doesn't touch the serial port.
- `mic_live.py` + `mic_live.ps1`: live mic and packet monitor every 0.5 s (below).

## Live mic and packet monitor (`mic_live.ps1`)

On the laptop, open PowerShell in `NoiseMonitoring\Software`:

```powershell
powershell -ExecutionPolicy Bypass -File .\mic_live.ps1                 # default Pi 10.250.98.156, 30 min
powershell -ExecutionPolicy Bypass -File .\mic_live.ps1 -PiHost noise.local -Minutes 10
```

It runs `mic_live.py` on the Pi over SSH and prints one line every 0.5 s (4 packets of 125 ms), coloured by state, with a beep when the state changes:

| Colour | State | Meaning | Action |
|---|---|---|---|
| Green | `LIVE` | Real sound | Mic OK, go on to the frequency test |
| Yellow | `GARBAGE` | Random bits (full-scale peak, corr ≈ 0, 2^k spikes) | Loose contact or floating SD: check SD/SCK/WS wires, add 100 kΩ SD→GND |
| Red | `NO DATA` | Samples exactly 0 | Mic not driving SD: check VDD 3.3 V, SCK/WS ≈ 1.6 V, L/R→GND |
| Magenta | `NO STREAM` | No packets from the ESP32 for > 1.5 s | USB cable, ESP32 reset, firmware |

Example line:

```
16:01:06.3  NO DATA   ~  nan dB  rms -inf dBFS  peak -inf  zeros 100%  corr nan  flips 0  f 0 Hz  |          |  pkt 4 dt 128-130ms bad 0 calib 2.312 mode 0
```

| Field | Meaning | Healthy value |
|---|---|---|
| `~xx dB` | Rough level = dBFS(rms) + 123 (uncalibrated, Z-weighted, includes the 3.01 dB offset) | Quiet room about 35–45, speech about 60–70 |
| `rms` / `peak` | Level in dBFS (0 = digital full scale) | Peak well below 0 |
| `zeros` | Share of samples that are exactly 0 | 0% |
| `corr` | Lag-1 correlation between neighbouring samples | > 0.9 with sound (quiet room can be lower) |
| `flips` | Single-sample spikes of size 2^k (I2S bit errors) | 0 |
| `f` | Loudest frequency in the 0.5 s block | The test tone when one is playing |
| `|###|` | Level bar | Moves when you clap or speak |
| `pkt` | Packets received since start | Rises by 4 per line |
| `dt` | Min–max interval between ESP32 timestamps | About 115–135 ms (ideal 125) |
| `bad` | Corrupt packets (bad end marker) | 0 |
| `calib` / `mode` | Multiplier from ESP32 NVS / 0 = streaming, 1 = calibration | — |

Notes:

- While it runs, the app's serial reader on the Pi is **paused**, so Grafana gets no new data. It resumes automatically on Ctrl+C, a closed window, a lost SSH connection or the `-Minutes` limit. A guard process also resumes it if the script gets killed.
- Every line is also written to `/tmp/mic_live.log` on the Pi, so it can be followed from elsewhere: `ssh alvi@10.250.98.156 tail -F /tmp/mic_live.log`.
- Only run one monitor at a time. `mic_live`, `capture_raw` and `mic_watch`'s deep check all use the same port. `mic_live.py` enforces this with a lock (`/tmp/mic_live.lock`): a second copy exits with "already running".
- After a burst of garbage, the ESP32's IIR filters (INMP441 EQ + DC blocker) keep ringing for a few seconds as a decaying sub-20 Hz signal with corr = 1.00. That is **not** sound, so `mic_live` reports it as `NO DATA` (rule: f < 20 Hz and corr > 0.995, or rms < −100 dBFS). Real mic self-noise sits around −87 dBFS and is broadband.

First run, 2026-11-23 16:01: `NO DATA` (zeros 100%), while packets were fine (`dt` 115–130 ms, `bad 0`). The ESP32 and USB are healthy and the mic is sending nothing.

## Environment (how the system runs)

| Part | Details |
|---|---|
| Mic | INMP441 (I2S, 24-bit, −26 dBFS @ 94 dB SPL, L/R → GND = left slot) |
| MCU | ESP32-S3, firmware `Software/edge.cpp` (+ `sos-iir-filter.h`, not in repo). I2S pins SCK=GPIO39, WS=GPIO9, SD=GPIO15; 48 kHz, 32-bit, `ONLY_LEFT`. Applies INMP441 EQ + DC blocker, sends 6000-sample float32 frames every 125 ms over USB CDC (`/dev/ttyACM0`). Buttons UP=GPIO3, DOWN=GPIO10; hold both 2 s = calibration mode; multiplier step 0.0625, saved to NVS after 8 s. |
| Frame | `0xAA55AA55` + `<I ts_ms, f lat, f lon, f calib, f batt, f mode>` + 6000 × float32 + `0x55AA55AA` = 24 032 bytes |
| Pi | Raspberry Pi, Debian 13, user `alvi`, host `noise.local` (on a phone hotspot mDNS doesn't work, so use the IP, e.g. `10.250.98.156`; find it with `hostname -I` or the hotspot's device list). |
| Live service | `program_TA.service` → `~/Documents/venv/bin/python3 ~/Documents/gps2.py` (`Restart=always`, user `alvi`). `gps2.py` = repo `Software/main.py` (only comments differ). Restarting it needs sudo. |
| Repo copy on Pi | `~/NoiseMonitoring/Software` (copied with scp; the repo is private so the Pi has no git access yet). Backups: `~/backups/Documents_20261123_145819.tar.gz`. |
| Data path | `main.py` → MQTT (mosquitto, localhost:1883) → Telegraf (`mqtt_consumer`, tag `host_alat_1`) → InfluxDB v2 (bucket `PengukuranKebisingan`, org `ITB`) → Grafana dashboard *Noise Monitoring* (uid `adt24kk`, device variable `no_dev`, e.g. `dev_001`). Server address: see `Hardware/TelegrafConfig.txt` (not in git). |
| Publish rate | 1 value per minute in streaming mode (`mode 0`), 1 per second in calibration mode (`mode 1`). |

### Practical notes

- **Using the serial port without sudo:** pause the service's reader with `kill -STOP $(fuser /dev/ttyACM0)`, use the port, then `kill -CONT <pid>`. `capture_raw` instructions, `mic_live.py` and `mic_watch.py --deep` all do this. Only one of them at a time.
- **Don't use `pgrep -f` / `pkill -f` inside `ssh '...'`**: the pattern matches the remote shell's own command line. Get PIDs with `fuser` instead.
- **From Windows PowerShell, quotes inside `ssh "..."` get stripped.** A `grep -E "a|b"` turns into a pipe on the Pi. Use Git Bash, or put the commands in a script on the Pi.
- Telegraf sometimes times out writing to InfluxDB (batches dropped) while the server itself responds. Worth watching.
- To deploy fixes to the live service: back up `~/Documents/gps2.py`, copy `Software/main.py` over it, `sudo systemctl restart program_TA`.
- The ESP32 currently has calib multiplier **2.3125** stored. Reset it to 1.0 before calibrating.

## Files added in this session

| File | Purpose |
|---|---|
| `Software/capture_raw.py` | Record N seconds from the ESP32 and analyse it (continuity, zeros, 2^k bit flips, correlation, FFT, 1/3-octave levels, test-tone band); saves `.wav` + `_plot.png` |
| `Software/audit_frequency.py` | Software-only audit with simulated tones (ESP32 IIR response, A/C tables vs IEC 61672-1, band levels for a 94 dB sine, low-band reset error, white/pink noise slope) |
| `Software/mic_watch.py` | Mic state every 5 s from the service log (no port access); optional deep check |
| `Software/mic_live.py` | Live mic and packet monitor every 0.5 s straight from the port (pauses/resumes the service reader, single-instance lock, logs to `/tmp/mic_live.log`) |
| `Software/mic_live.ps1` | Windows launcher for `mic_live.py` over SSH, with colours and a beep on state change |
| `Software/i2s_slot_test/i2s_slot_test.ino` | ESP32 test sketch: reads both I2S slots and reports ZERO / RANDOM BITS / AUDIO per slot (not compiled yet) |
| `Software/sekar.md` | This document |
