"""Live INMP441 Connection, Audio Cue, Audio Queue & Time-Domain Waveform Monitor."""

import asyncio
import json
import os
import struct
import sys
import time
import urllib.request

try:
    import winsound
except ImportError:
    winsound = None

import websockets

PROJECT_DIR = os.path.dirname(os.path.abspath(__file__))
IP_FILE = os.path.join(PROJECT_DIR, ".last_esp32_ip.txt")


def get_target_ip():
    if len(sys.argv) > 1 and sys.argv[1].strip():
        return sys.argv[1].strip()
    if os.path.exists(IP_FILE):
        with open(IP_FILE, "r", encoding="utf-8") as f:
            ip = f.read().strip()
            if ip:
                return ip
    return "192.168.137.130"


def beep_connected():
    if winsound:
        try:
            winsound.Beep(880, 100)
            winsound.Beep(1320, 140)
        except Exception:
            pass


def beep_disconnected():
    if winsound:
        try:
            winsound.Beep(330, 160)
        except Exception:
            pass


def render_waveform_ascii(min_vals, max_vals, width=64, height=9):
    """Render peak-preserving min/max int16 waveform as ASCII time-domain scope."""
    mid = height // 2
    grid = [[" " for _ in range(width)] for _ in range(height)]
    for x in range(width):
        grid[mid][x] = "-"

    if not min_vals or not max_vals:
        msg = " (waiting for binary waveform frame from ESP32...) "
        start = max(0, (width - len(msg)) // 2)
        for i, ch in enumerate(msg):
            if start + i < width:
                grid[mid][start + i] = ch
        return ["  +1.0 |" + "".join(grid[0]) + "|"] + [
            f"  {' 0.0' if r == mid else '    '} |" + "".join(grid[r]) + "|"
            for r in range(1, height - 1)
        ] + ["  -1.0 |" + "".join(grid[height - 1]) + "|"]

    n = len(min_vals)
    # Auto-zoom indicator so faint signals are also visible if max < 0.05
    peak_i16 = max(max(abs(v) for v in min_vals), max(abs(v) for v in max_vals), 1)
    scale = 32768.0
    zoom_label = "1.0 FS"
    if peak_i16 < 1638:
        scale = max(64.0, float(peak_i16) * 1.25)
        zoom_label = f"{scale/32768.0:.4f} FS (auto-zoom)"

    for x in range(width):
        i0 = int(x * n / width)
        i1 = max(i0 + 1, int((x + 1) * n / width))
        lo = min(min_vals[i0:i1]) / scale
        hi = max(max_vals[i0:i1]) / scale
        lo = max(-1.0, min(1.0, lo))
        hi = max(-1.0, min(1.0, hi))
        y_top = int(round((1.0 - hi) * 0.5 * (height - 1)))
        y_bot = int(round((1.0 - lo) * 0.5 * (height - 1)))
        y_top = max(0, min(height - 1, y_top))
        y_bot = max(0, min(height - 1, y_bot))
        for y in range(y_top, y_bot + 1):
            grid[y][x] = "|" if y_bot > y_top else "*"

    lines = [f"  Time-Domain Waveform (min/max envelope, scale: +/-{zoom_label}):"]
    for r in range(height):
        if r == 0:
            lbl = "+FS"
        elif r == mid:
            lbl = " 0 "
        elif r == height - 1:
            lbl = "-FS"
        else:
            lbl = "   "
        lines.append(f"  {lbl} |{''.join(grid[r])}|")
    return lines


def fmt_db(v, unit):
    if v is None:
        return f"--.- {unit}"
    return f"{v:.1f} {unit}"


async def run_monitor(ip, once=False):
    uri = f"ws://{ip}/ws/telemetry"
    latest_metrics = {}
    wf_min = []
    wf_max = []
    wf_seq = 0
    wf_frames = 0
    prev_connected = None

    # Fetch initial snapshot via HTTP
    try:
        with urllib.request.urlopen(f"http://{ip}/api/metrics", timeout=3) as resp:
            latest_metrics = json.loads(resp.read().decode("utf-8", "replace"))
    except Exception:
        pass

    async with websockets.connect(uri, open_timeout=5) as ws:
        t_start = time.time()
        last_draw = 0.0
        while True:
            try:
                msg = await asyncio.wait_for(ws.recv(), timeout=1.5)
                if isinstance(msg, str):
                    pkt = json.loads(msg)
                    if pkt.get("type") == "metrics" and isinstance(pkt.get("data"), dict):
                        latest_metrics = pkt["data"]
                else:
                    if len(msg) >= 16:
                        magic, ftype, flags, seq, fs, cnt, meta = struct.unpack_from("<HBBIIHH", msg, 0)
                        if magic == 0x5355 and ftype == 2 and len(msg) >= 16 + cnt * 4:
                            wf_min = [struct.unpack_from("<h", msg, 16 + i * 4)[0] for i in range(cnt)]
                            wf_max = [struct.unpack_from("<h", msg, 18 + i * 4)[0] for i in range(cnt)]
                            wf_seq = seq
                            wf_frames += 1
            except asyncio.TimeoutError:
                pass

            now = time.time()
            if now - last_draw >= 0.6 or (once and wf_frames > 0):
                last_draw = now
                hw = latest_metrics.get("audio_hw") or {}
                connected = bool(hw.get("mic_connected", False))
                slot = hw.get("active_slot", "LEFT")
                if prev_connected != connected:
                    if connected:
                        beep_connected()
                    elif prev_connected is not None:
                        beep_disconnected()
                    prev_connected = connected

                if not once:
                    os.system("cls" if os.name == "nt" else "clear")

                print("=" * 74)
                print(f"  SUARA ESP32-S3 — LIVE INMP441 & TIME-DOMAIN MONITOR (http://{ip}/)")
                print("  Pins: SCK=42 | WS=40 | SD=41 | L/R=GND | VDD=3.3V | GND=GND")
                print("=" * 74)
                if connected:
                    print(f"  STATUS      : [ CONNECTED - INMP441 ACTIVE ({slot} SLOT) ]")
                else:
                    print("  STATUS      : [ NO SIGNAL - SD=0x00000000 (CHECK WIRING/MIC) ]")

                print(
                    f"  Live Level  : LAeq={fmt_db(latest_metrics.get('laeq'), 'dBA'):10s} | "
                    f"LZeq={fmt_db(latest_metrics.get('lzeq'), 'dBZ'):10s} | "
                    f"LCeq={fmt_db(latest_metrics.get('lceq'), 'dBC'):10s} | "
                    f"RMS={fmt_db(latest_metrics.get('waveform_rms_dbfs'), 'dBFS')}"
                )
                print("")
                for line in render_waveform_ascii(wf_min, wf_max):
                    print(line)
                print(f"  Waveform WS : frames={wf_frames} seq={wf_seq} points={len(wf_min)}")
                print("")
                print(
                    f"  I2S Left    : nonzero={hw.get('left_nonzero',0):3d}/512 | "
                    f"peak={hw.get('left_peak_abs',0):8d} | raw0=0x{hw.get('raw_left0',0):08X}"
                )
                print(
                    f"  I2S Right   : nonzero={hw.get('right_nonzero',0):3d}/512 | "
                    f"peak={hw.get('right_peak_abs',0):8d} | raw0=0x{hw.get('raw_right0',0):08X}"
                )
                print(
                    f"  Signal Corr : lag1={hw.get('lag1_corr',0.0):.3f} | "
                    f"zero_blocks={hw.get('zero_blocks',0)}"
                )
                print(
                    f"  Audio Queue : acquired={latest_metrics.get('samples_acquired',0)} | "
                    f"lost={latest_metrics.get('samples_lost',0)} | "
                    f"clipped={latest_metrics.get('samples_clipped',0)} | "
                    f"coverage={latest_metrics.get('coverage_pct',0.0):.1f}%"
                )
                print("=" * 74)
                if not once:
                    print("  (Press Ctrl+C to return to SUARA Control Center)")

            if once and (wf_frames >= 1 or (now - t_start) > 4.5):
                break


if __name__ == "__main__":
    target_ip = get_target_ip()
    once_flag = "--once" in sys.argv
    try:
        asyncio.run(run_monitor(target_ip, once=once_flag))
    except KeyboardInterrupt:
        pass
