#!/usr/bin/env python3
"""
SONOMETRI V7 — Raspberry Pi 4 Standalone Acoustic Monitoring Node (`sonometri-rpi4-01` / `2_rpi4`)
Does EVERYTHING Node 1 (ESP32-S3) does and connects directly to https://sonometri.vercel.app/api/ingest:
  - 48 kHz 24-bit I2S INMP441 capture (auto-detects googlevoicehat I2S, USB mic, or --input sim)
  - Exact IEC 61672-1 Class 1 & IEC 61260-1 DSP (A/C/Z, Fast, L10/L50/L90, 31-band Octave, 96-pt FFT, 64-pt Wave)
  - Optional 1.3" SH1106 OLED live readout (I2C1 GPIO2/3, 0x3C)
  - Wi-Fi BSSID Positioning (WPS) scan for GPS-free location resolution
  - 62-day local offline SQLite WAL ring buffer + automatic deduplicated cloud backfill
  - Persistent HTTPS Keep-Alive push (supports 1s live mode OR quota-friendly batch mode!)
  - Local emergency HTTP status server on port 8080 (/api/live, /api/status)
"""

import argparse
import json
import math
import os
import signal
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
from http.server import BaseHTTPRequestHandler, HTTPServer
from typing import Dict, List, Optional, Tuple
import numpy as np

from sonometri_dsp import SonometriDSP, SAMPLE_RATE_HZ, INMP441_SENS_DBFS_94, run_iec_selftest
from storage_local import LocalStorage62Day
from wifi_wps import scan_wifi_aps, get_wifi_rssi_dbm, get_rpi_memory_bytes, get_cpu_temp_c
from oled_sh1106 import OledSH1106


def detect_alsa_device(preferred: str = "auto") -> Tuple[str, str]:
    """Return (alsa_device, label) for I2S INMP441 or USB mic."""
    if preferred not in ("auto", "i2s", "usb", "sim"):
        return preferred, f"custom:{preferred}"
    if preferred == "sim":
        return "sim", "sim_iec_test"
    try:
        out = subprocess.check_output(["arecord", "-l"], text=True, stderr=subprocess.DEVNULL, timeout=3)
    except Exception:
        return "default", "alsa_default"

    i2s_dev = None
    usb_dev = None
    for line in out.splitlines():
        lo = line.lower()
        if line.startswith("card "):
            parts = line.split(":")
            card_num = parts[0].replace("card", "").strip()
            if any(k in lo for k in ("googlevoicehat", "i2s", "sndrpii2scard", "inmp441", "voicehat")):
                i2s_dev = f"plughw:{card_num},0"
            elif "usb" in lo and not usb_dev:
                usb_dev = f"plughw:{card_num},0"

    if preferred == "i2s" and i2s_dev:
        return i2s_dev, "i2s_inmp441"
    if preferred == "usb" and usb_dev:
        return usb_dev, "usb_mic"
    if i2s_dev:
        return i2s_dev, "i2s_inmp441"
    if usb_dev:
        return usb_dev, "usb_mic"
    return "default", "alsa_default"


class AudioStreamReader:
    """Reads continuous 1-second 48 kHz mono normalized audio blocks via ALSA arecord or sim."""

    def __init__(self, input_mode: str = "auto"):
        self.alsa_dev, self.label = detect_alsa_device(input_mode)
        self.proc: Optional[subprocess.Popen] = None
        self.channel_idx = 0  # Auto-selects Left (0) or Right (1) if L/R pin is tied to 3V3
        self._sim_t = 0

    def _start_arecord(self) -> None:
        self.stop()
        cmd = [
            "arecord",
            "-D", self.alsa_dev,
            "-f", "S32_LE",
            "-r", str(SAMPLE_RATE_HZ),
            "-c", "2",
            "-t", "raw",
            "--buffer-time=250000",
        ]
        self.proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)

    def read_1s_block(self) -> np.ndarray:
        if self.alsa_dev == "sim":
            time.sleep(1.0)
            t = (np.arange(SAMPLE_RATE_HZ, dtype=np.float64) + self._sim_t) / SAMPLE_RATE_HZ
            self._sim_t += SAMPLE_RATE_HZ
            # Realistic ambient ~56 dBA + gentle 440 Hz tone + soft pink-ish variation
            base_rms = 10.0 ** ((INMP441_SENS_DBFS_94 - 38.0) / 20.0)
            sig = base_rms * (0.9 * np.sin(2.0 * math.pi * 440.0 * t) + 0.6 * np.random.randn(SAMPLE_RATE_HZ))
            return sig

        if self.proc is None or self.proc.poll() is not None or self.proc.stdout is None:
            self._start_arecord()

        # 1 second stereo S32_LE = 48000 * 2 * 4 bytes = 384,000 bytes
        need = SAMPLE_RATE_HZ * 2 * 4
        buf = bytearray()
        while len(buf) < need:
            assert self.proc and self.proc.stdout
            chunk = self.proc.stdout.read(need - len(buf))
            if not chunk:
                time.sleep(0.25)
                self._start_arecord()
                buf.clear()
                continue
            buf.extend(chunk)

        raw = np.frombuffer(buf, dtype="<i4").reshape(-1, 2)
        # Auto-pick active channel (handles L/R tied to GND or 3V3 seamlessly!)
        rms0 = float(np.mean(np.abs(raw[:2048, 0].astype(np.float64))))
        rms1 = float(np.mean(np.abs(raw[:2048, 1].astype(np.float64))))
        if rms1 > rms0 * 4.0 and rms1 > 500.0:
            self.channel_idx = 1
        elif rms0 > rms1 * 4.0 and rms0 > 500.0:
            self.channel_idx = 0

        # S32_LE MSB-aligned 24-bit -> shift right 8 bits and normalize by 2^23
        s24 = (raw[:, self.channel_idx] >> 8).astype(np.float64)
        return s24 / 8388608.0

    def stop(self) -> None:
        if self.proc is not None:
            try:
                self.proc.terminate()
                self.proc.wait(timeout=2)
            except Exception:
                try:
                    self.proc.kill()
                except Exception:
                    pass
            self.proc = None


class CloudPusher:
    def __init__(self, url: str, api_key: str = ""):
        self.url = url
        self.api_key = api_key
        self.tx_ok = 0
        self.tx_err = 0
        self.last_code = 0

    def post(self, payload: Dict) -> bool:
        data = json.dumps(payload, separators=(",", ":")).encode("utf-8")
        headers = {
            "Content-Type": "application/json",
            "User-Agent": "SONOMETRI-RPi4/1.0",
        }
        if self.api_key:
            headers["Authorization"] = f"Bearer {self.api_key}"
        req = urllib.request.Request(self.url, data=data, headers=headers, method="POST")
        try:
            with urllib.request.urlopen(req, timeout=8) as resp:
                self.last_code = int(resp.status)
                if 200 <= self.last_code < 300:
                    self.tx_ok += 1
                    return True
                self.tx_err += 1
                return False
        except urllib.error.HTTPError as e:
            self.last_code = int(e.code)
            self.tx_err += 1
            return False
        except Exception:
            self.last_code = -1
            self.tx_err += 1
            return False


def start_local_http_server(port: int, state_ref: Dict) -> Optional[HTTPServer]:
    if port <= 0:
        return None

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            return

        def do_GET(self):
            if self.path.startswith("/api/live"):
                body = json.dumps(state_ref.get("latest", {})).encode("utf-8")
            elif self.path.startswith("/api/status"):
                body = json.dumps(state_ref.get("status", {})).encode("utf-8")
            else:
                body = json.dumps({"ok": True, "node": state_ref.get("status", {})}).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    try:
        srv = HTTPServer(("0.0.0.0", port), Handler)
        t = threading.Thread(target=srv.serve_forever, daemon=True)
        t.start()
        return srv
    except Exception:
        return None


def main() -> int:
    ap = argparse.ArgumentParser(description="SONOMETRI V7 Raspberry Pi 4 Acoustic Node")
    ap.add_argument("--device-id", default=os.getenv("SONOMETRI_DEVICE_ID", "sonometri-rpi4-01"))
    ap.add_argument("--source-mode", default=os.getenv("SONOMETRI_SOURCE_MODE", "2_rpi4"))
    ap.add_argument("--cloud-url", default=os.getenv("SONOMETRI_CLOUD_URL", "https://sonometri.vercel.app/api/ingest"))
    ap.add_argument("--api-key", default=os.getenv("INGEST_API_KEY", ""))
    ap.add_argument("--input", default=os.getenv("SONOMETRI_INPUT", "auto"), help="auto|i2s|usb|sim|<alsa_dev>")
    ap.add_argument("--cal-offset", type=float, default=float(os.getenv("SONOMETRI_CAL_OFFSET", "0.0")))
    ap.add_argument("--batch", type=int, default=int(os.getenv("SONOMETRI_BATCH_SEC", "1")), help="Seconds per HTTPS push (1=live 1s, 5=Vercel 30d quota-safe batch)")
    ap.add_argument("--db-path", default=os.getenv("SONOMETRI_DB_PATH", os.path.join(os.path.dirname(__file__), "data", "sonometri_rpi4_62d.sqlite")))
    ap.add_argument("--http-port", type=int, default=int(os.getenv("SONOMETRI_HTTP_PORT", "8080")))
    ap.add_argument("--selftest", action="store_true", help="Run IEC 1 kHz 94 dB SPL DSP verification and exit")
    args = ap.parse_args()

    if args.selftest:
        return 0 if run_iec_selftest() else 1

    stop_flag = False

    def _on_sig(signum, frame):
        nonlocal stop_flag
        stop_flag = True

    signal.signal(signal.SIGINT, _on_sig)
    signal.signal(signal.SIGTERM, _on_sig)

    dsp = SonometriDSP(cal_offset_db=args.cal_offset)
    store = LocalStorage62Day(args.db_path)
    oled = OledSH1106()
    audio = AudioStreamReader(args.input)
    cloud = CloudPusher(args.cloud_url, args.api_key)

    shared_state: Dict = {"latest": {}, "status": {}}
    start_local_http_server(args.http_port, shared_state)

    print(
        f"[SONOMETRI RPi4] Started device={args.device_id} source={args.source_mode} "
        f"input={audio.alsa_dev} ({audio.label}) oled={oled.ready} batch={args.batch}s -> {args.cloud_url}",
        flush=True,
    )

    tick = 0
    seq = store.next_seq()
    pending_batch: List[Dict] = []
    cached_aps: List[Dict] = []
    last_min_save = time.time()

    try:
        while not stop_flag:
            block = audio.read_1s_block()
            ac = dsp.process_normalized_block(block)
            now_ms = int(time.time() * 1000)
            now_iso = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(now_ms / 1000.0))

            if tick % 30 == 0 or tick < 2:
                cached_aps = scan_wifi_aps(8)

            mem_free, mem_tot = get_rpi_memory_bytes()
            rssi = get_wifi_rssi_dbm()
            include_spec = (tick % 5 == 0)

            rec: Dict = {
                "device_id": args.device_id,
                "seq": seq,
                "ts_ms": now_ms,
                "recorded_at": now_iso,
                "laeq_db": ac.laeq_db,
                "lceq_db": ac.lceq_db,
                "lzeq_db": ac.lzeq_db,
                "laf_max_db": ac.laf_max_db,
                "lc_peak_db": ac.lc_peak_db,
                "l10_db": ac.l10_db,
                "l50_db": ac.l50_db,
                "l90_db": ac.l90_db,
                "dom_hz": ac.dom_hz,
                "sram_free": mem_free,
                "psram_free": mem_tot,
                "rssi": rssi,
                "oled_ok": oled.ready,
                "source_mode": args.source_mode,
            }
            if include_spec:
                rec["oct31"] = ac.oct31
                rec["fft96"] = ac.fft96
                rec["wave64"] = ac.wave64
            if (tick % 30 == 0 or tick < 3) and cached_aps:
                rec["wifi_aps"] = cached_aps

            pending_batch.append(rec)
            seq += 1

            # Update local OLED & emergency local HTTP API
            oled.render(ac.laeq_db, ac.lceq_db, ac.dom_hz, cloud.last_code == 200, rssi)
            shared_state["latest"] = rec
            shared_state["status"] = {
                "device_id": args.device_id,
                "source_mode": args.source_mode,
                "input": audio.label,
                "oled_ok": oled.ready,
                "cpu_temp_c": get_cpu_temp_c(),
                "rssi": rssi,
                "cloud_ok": cloud.tx_ok,
                "cloud_err": cloud.tx_err,
                "last_http": cloud.last_code,
                "local_storage": store.stats(),
            }

            # Push live packet or batch to Cloud
            batch_sz = max(1, min(30, args.batch))
            if len(pending_batch) >= batch_sz:
                payload = pending_batch[0] if len(pending_batch) == 1 else {
                    "records": pending_batch,
                    **({"wifi_aps": cached_aps} if cached_aps else {}),
                }
                ok = cloud.post(payload)
                if ok:
                    if tick % 15 == 0 or tick < 3:
                        print(
                            f"[CLOUD] POST {cloud.last_code} OK (ok={cloud.tx_ok} err={cloud.tx_err} "
                            f"LAeq={ac.laeq_db:.1f} dBA dom={ac.dom_hz:.0f} Hz spec={'FULL' if include_spec else '1S'})",
                            flush=True,
                        )
                    # Backfill up to 10 offline records whenever online
                    if tick % 10 == 0:
                        unsynced = store.get_unsynced_batch(10)
                        if unsynced and cloud.post({"records": unsynced}):
                            store.mark_synced([int(x["seq"]) for x in unsynced])
                else:
                    # Offline! Persist latest record safely to 62-day local SQLite ring buffer
                    store.append(pending_batch[-1], synced=False)
                    if tick % 15 == 0:
                        print(f"[CLOUD] Offline (HTTP={cloud.last_code}) -> buffered locally ({store.stats()['pending']} pending)", flush=True)
                pending_batch.clear()

            # Save 1-minute local archive record (exact parity with ESP32-S3 62-day ring buffer)
            if time.time() - last_min_save >= 60.0:
                last_min_save = time.time()
                store.append(rec, synced=(cloud.last_code == 200))

            tick += 1
    finally:
        audio.stop()
        print("[SONOMETRI RPi4] Stopped cleanly.", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
