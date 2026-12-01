#!/usr/bin/env python3
"""
mic_live.py — Live mic status every 0.5 s, straight from the ESP32 stream.

While running, the main service's serial reader is PAUSED (SIGSTOP) so this script
gets the port; it is resumed (SIGCONT) when this script exits for any reason
(Ctrl+C, SSH disconnect, crash, --minutes limit). A detached guard process also
resumes it if this script is killed with -9.

States per 0.5 s block:
  NO STREAM : no frames from the ESP32 (USB/firmware problem)
  NO DATA   : samples ~all exactly 0 -> mic not driving SD (power/clock/SD wire)
  GARBAGE   : random bits -> floating SD line / bad contact / bit errors
  LIVE      : real sound

Usage on the Pi (folder with capture_raw.py):
    ~/Documents/venv/bin/python3 mic_live.py [--minutes 30]
"""
import argparse
import atexit
import os
import signal
import subprocess
import sys
import time

import numpy as np
import serial

import capture_raw as C

FS = C.FS
BLOCK_FRAMES = 4                     # 4 x 125 ms = 0.5 s
FULL = C.FULL_SCALE
SPL_OFFSET = 94 + 3.0103 + 26        # rough dB SPL = dBFS(rms) + 123 (uncalibrated, Z)

_paused_pid = None


def resume():
    global _paused_pid
    if _paused_pid:
        subprocess.run(["kill", "-CONT", _paused_pid])
        _paused_pid = None


def pause_reader(port, strict=True):
    """SIGSTOP the main service's reader holding the port (also one that opens it
    later, e.g. after a reboot); return its pid or None. Called at start and every 2 s."""
    global _paused_pid
    out = subprocess.run(["fuser", port], capture_output=True, text=True).stdout.split()
    others = [p for p in out if p != str(os.getpid())]
    pid = None
    for p in others:
        try:
            cmd = open(f"/proc/{p}/cmdline").read()
        except OSError:
            continue
        if "spawn_main" in cmd:
            pid = p
        elif strict:
            sys.exit(f"{port} is held by an unexpected process ({p}); not touching it.")
    if pid is None or pid == _paused_pid:
        return pid
    subprocess.run(["kill", "-STOP", pid])
    _paused_pid = pid
    # Guard: resume the reader as soon as this process disappears, even after kill -9
    subprocess.Popen(
        ["sh", "-c", f"while kill -0 {os.getpid()} 2>/dev/null; do sleep 1; done; kill -CONT {pid}"],
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        start_new_session=True)
    return pid


def analyse(x):
    zeros = float(np.mean(x == 0))
    rms = float(np.sqrt(np.mean(x ** 2)))
    peak = float(np.max(np.abs(x)))
    r1 = float(np.corrcoef(x[:-1], x[1:])[0, 1]) if np.std(x) > 0 else float("nan")
    e = x[1:-1] - 0.5 * (x[:-2] + x[2:])
    mad = np.median(np.abs(e - np.median(e))) + 1e-9
    spk = np.where((np.abs(e) > 20 * mad) & (np.abs(e) > 1000))[0]
    flips = 0
    if len(spk):
        lg = np.log2(np.abs(e[spk]) / 1.0023)
        flips = int(np.sum(np.abs(lg - np.round(lg)) < 0.05))
    X = np.abs(np.fft.rfft(x * np.hanning(len(x))))
    f = np.fft.rfftfreq(len(x), 1 / FS)
    m = f > 15
    fpk = float(f[m][np.argmax(X[m])]) if rms > 0 else 0.0
    rms_db = 20 * np.log10(rms / FULL) if rms > 0 else -np.inf
    peak_db = 20 * np.log10(peak / FULL) if peak > 0 else -np.inf

    # INMP441 self-noise is about -87 dBFS; anything far below is only the ESP32
    # IIR filters ringing down after the data stopped, not sound.
    ringing = fpk < 20 and r1 > 0.995            # pure sub-20 Hz decay = IIR tail
    if zeros > 0.9 or rms_db < -100 or ringing:
        state = "NO DATA"
    elif flips >= 3 or peak >= 0.95 * FULL or (r1 < 0.3 and rms_db > -50):
        state = "GARBAGE"
    else:
        state = "LIVE"
    return state, rms_db, peak_db, zeros, r1, flips, fpk


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-p", "--port", default="/dev/ttyACM0")
    ap.add_argument("--minutes", type=float, default=30, help="auto-stop after N minutes")
    ap.add_argument("--log", default="/tmp/mic_live.log", help="also append every line here")
    a = ap.parse_args()

    logf = open(a.log, "a", buffering=1) if a.log else None

    def out(msg):
        print(msg, flush=True)
        if logf:
            logf.write(msg + "\n")

    # Only one monitor at a time: a second one would resume the service reader
    # while the first is still reading the port.
    import fcntl
    lock = open("/tmp/mic_live.lock", "w")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        sys.exit("mic_live is already running (another window/session). Close that one first.")

    for s in (signal.SIGHUP, signal.SIGTERM, signal.SIGINT):
        signal.signal(s, lambda *_: sys.exit(0))
    atexit.register(resume)

    pid = pause_reader(a.port)
    out(f"mic_live: service reader {'paused (pid ' + pid + ')' if pid else 'not running'}; "
        f"auto-stop in {a.minutes:g} min. Ctrl+C to stop.")

    ser = serial.Serial(a.port, 115200, timeout=0.05)
    ser.reset_input_buffer()
    buf, frames = bytearray(), []
    n_pkt, n_bad, prev_ts = 0, 0, None
    t_end = time.time() + a.minutes * 60
    last_frame_t = time.time()
    last_print = time.time()
    last_check = time.time()
    try:
        while time.time() < t_end:
            buf += ser.read(16384)
            new, buf, bad = C.parse_frames(buf)
            n_bad += bad
            if new:
                frames += new
                last_frame_t = time.time()
            now = time.time()
            if now - last_check > 2:
                last_check = now
                newpid = pause_reader(a.port, strict=False)
                if newpid and newpid != pid:
                    pid = newpid
                    out(f"mic_live: service reader started later; paused it too (pid {pid}).")
            if len(frames) >= BLOCK_FRAMES:
                blk = frames[:BLOCK_FRAMES]
                frames = frames[BLOCK_FRAMES:]
                x = np.concatenate([fr["x"] for fr in blk]).astype(np.float64)
                ts = [fr["ts"] for fr in blk]
                dts = np.diff(([prev_ts] if prev_ts is not None else []) + ts)
                prev_ts = ts[-1]
                n_pkt += len(blk)
                dt_txt = f"{int(dts.min())}-{int(dts.max())}ms" if len(dts) else "  -   "
                pkt_txt = (f"pkt {n_pkt:5d} dt {dt_txt:>9s} bad {n_bad:2d} "
                           f"calib {blk[-1]['calib']:.3f} mode {int(blk[-1]['mode'])}")
                st, rdb, pdb, z, r1, fl, fpk = analyse(x)
                spl = rdb + SPL_OFFSET if np.isfinite(rdb) else float("nan")
                bar = "#" * int(max(0, min(20, (spl - 30) / 4))) if np.isfinite(spl) else ""
                out(f"{time.strftime('%H:%M:%S')}.{int(now * 10) % 10}  {st:9s} "
                    f"~{spl:5.1f} dB  rms {rdb:6.1f} dBFS  peak {pdb:6.1f}  "
                    f"zeros {100*z:3.0f}%  corr {r1:5.2f}  flips {fl:3d}  f {fpk:5.0f} Hz  "
                    f"|{bar:<20}|  {pkt_txt}")
                last_print = now
            elif now - last_frame_t > 1.5 and now - last_print > 0.5:
                out(f"{time.strftime('%H:%M:%S')}  NO STREAM  no frames from ESP32 for "
                    f"{now - last_frame_t:.1f} s")
                last_print = now
    finally:
        ser.close()
        resume()
        out("mic_live: service reader resumed.")


if __name__ == "__main__":
    main()
