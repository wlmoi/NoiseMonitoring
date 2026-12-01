#!/usr/bin/env python3
"""
mic_watch.py — Live status of the INMP441 mic while the main service keeps running.

Reads the [DIAG] lines that main.py / gps2.py writes every 5 s to the journal
(program_TA.service), so it does NOT take the serial port.

States:
  NO DATA  : samples are (almost) exactly zero -> mic not driving SD (wiring/power/clock)
  GARBAGE  : peak at digital full scale -> random bits on SD (floating line / bit errors)
  LIVE     : normal level -> looks like real sound

After LIVE has held for --confirm readings (default 3 = 15 s), a deep check runs:
the app's serial reader is paused for ~3 s, the raw stream is captured and checked
(lag-1 correlation, zero samples, 2^k bit-flip spikes, dominant frequency), then resumed.

Usage on the Pi:
    ~/Documents/venv/bin/python3 mic_watch.py              # every reading
    ~/Documents/venv/bin/python3 mic_watch.py --changes    # only state changes
    ~/Documents/venv/bin/python3 mic_watch.py --no-deep    # never touch the serial port
"""
import argparse
import math
import re
import subprocess
import sys
import time

FULL_SCALE = 8388607.0
DIAG_RE = re.compile(r"calib=([\d.]+).*?rms_raw=([\d.]+).*?peak_calibrated=([\d.]+).*?"
                     r"LZeq=([-\d.]+)dB\s+LAeq=([-\d.]+)dB")


def dbfs(v):
    return 20 * math.log10(v / FULL_SCALE) if v > 0 else -math.inf


def classify(rms_raw, peak_raw):
    if rms_raw < 50 and peak_raw < 2000:
        return "NO DATA"
    if peak_raw >= 0.95 * FULL_SCALE:
        return "GARBAGE"
    return "LIVE"


def deep_check(port, seconds=3.0):
    """Pause the app's serial reader, capture raw frames, analyse, resume."""
    import numpy as np
    import capture_raw as C

    holder = subprocess.run(["fuser", port], capture_output=True, text=True).stdout.split()
    pid = holder[0] if holder else None
    if pid:
        cmd = open(f"/proc/{pid}/cmdline").read()
        if "spawn_main" not in cmd:
            return f"deep check skipped: unexpected process {pid} holds {port}"
        subprocess.run(["kill", "-STOP", pid])
    try:
        frames, _ = C.capture(port, seconds)
    finally:
        if pid:
            subprocess.run(["kill", "-CONT", pid])
    if not frames:
        return "deep check: no frames received"
    x = np.concatenate([f["x"] for f in frames]).astype(np.float64)
    zeros = 100 * np.mean(x == 0)
    r1 = np.corrcoef(x[:-1], x[1:])[0, 1] if np.std(x) > 0 else float("nan")
    e = x[1:-1] - 0.5 * (x[:-2] + x[2:])
    mad = np.median(np.abs(e - np.median(e))) + 1e-9
    spk = np.where((np.abs(e) > 20 * mad) & (np.abs(e) > 1000))[0]
    lg = np.log2(np.abs(e[spk]) / 1.0023) if len(spk) else np.array([])
    flips = int(np.sum(np.abs(lg - np.round(lg)) < 0.05))
    X = np.abs(np.fft.rfft(x * np.hanning(len(x))))
    f = np.fft.rfftfreq(len(x), 1 / C.FS)
    m = f > 15
    fpk = f[m][np.argmax(X[m])]
    ok = zeros < 1 and r1 > 0.9 and flips < 3
    verdict = "MIC OK - real sound" if ok else "MIC NOT OK"
    return (f"DEEP CHECK: {verdict} | zeros {zeros:.1f}%  corr {r1:.3f}  "
            f"bit-flips {flips}  rms {dbfs(np.sqrt(np.mean(x**2))):.1f} dBFS  "
            f"loudest freq {fpk:.0f} Hz")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--unit", default="program_TA")
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--changes", action="store_true", help="print only state changes")
    ap.add_argument("--no-deep", action="store_true", help="never pause the reader")
    ap.add_argument("--confirm", type=int, default=3, help="LIVE readings before deep check")
    a = ap.parse_args()

    print(f"Watching {a.unit} (a reading every ~5 s). Ctrl+C to stop.", flush=True)
    j = subprocess.Popen(["journalctl", "-u", a.unit, "-f", "-n", "0", "-o", "cat"],
                         stdout=subprocess.PIPE, text=True, bufsize=1)
    prev, live_run, deep_done = None, 0, False
    try:
        for line in j.stdout:
            m = DIAG_RE.search(line)
            if not m:
                continue
            calib, rms_raw, peak_cal, lz, la = (float(v) for v in m.groups())
            peak_raw = peak_cal / calib if calib else peak_cal
            state = classify(rms_raw, peak_raw)
            now = time.strftime("%H:%M:%S")
            msg = (f"{now}  {state:8s} | LZeq {lz:6.1f} dB  LAeq {la:6.1f} dB | "
                   f"rms {dbfs(rms_raw):7.1f} dBFS  peak {dbfs(peak_raw):7.1f} dBFS")
            if not a.changes or state != prev:
                print(("*** " if state != prev and prev is not None else "    ") + msg, flush=True)
            live_run = live_run + 1 if state == "LIVE" else 0
            if state != "LIVE":
                deep_done = False
            if live_run >= a.confirm and not deep_done and not a.no_deep:
                print(f"{now}  {deep_check(a.port)}", flush=True)
                deep_done = True
            prev = state
    except KeyboardInterrupt:
        pass
    finally:
        j.terminate()


if __name__ == "__main__":
    sys.exit(main())
