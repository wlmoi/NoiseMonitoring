#!/usr/bin/env python3
"""
SONOMETRI V7 (RPi4) — Wi-Fi BSSID Positioning (WPS) Scanner & RPi4 System Health Telemetry
Produces the exact `wifi_aps` format expected by https://sonometri.vercel.app/api/ingest:
  [{"mac": "AA:BB:CC:DD:EE:FF", "rssi": -52, "ch": 6, "ssid": "Hotspot LSKK"}, ...]
"""

import os
import re
import shutil
import subprocess
from typing import Dict, List, Tuple


def _freq_to_channel(freq_mhz: int) -> int:
    if 2412 <= freq_mhz <= 2472:
        return (freq_mhz - 2407) // 5
    if freq_mhz == 2484:
        return 14
    if 5180 <= freq_mhz <= 5885:
        return (freq_mhz - 5000) // 5
    return 0


def scan_wifi_aps(max_aps: int = 8) -> List[Dict]:
    """Scan surrounding Wi-Fi APs using nmcli (Bookworm default) or iw fallback."""
    aps: List[Dict] = []

    if shutil.which("nmcli"):
        try:
            out = subprocess.check_output(
                ["nmcli", "-t", "-e", "no", "-f", "BSSID,SIGNAL,CHAN,SSID", "dev", "wifi", "list", "--rescan", "no"],
                timeout=4,
                stderr=subprocess.DEVNULL,
                text=True,
            )
            for line in out.splitlines():
                # BSSID contains colons: AA:BB:CC:DD:EE:FF:78:6:SSID
                m = re.match(r"^([0-9A-Fa-f]{2}(?::[0-9A-Fa-f]{2}){5}):(\d+):(\d+):(.*)$", line.strip())
                if not m:
                    continue
                mac = m.group(1).upper()
                sig_pct = int(m.group(2))
                ch = int(m.group(3))
                ssid = m.group(4).strip()[:32]
                # Convert nmcli 0..100% quality to approximate dBm (-100..-35)
                rssi = int(round(-100 + (sig_pct * 0.65)))
                aps.append({"mac": mac, "rssi": rssi, "ch": ch, "ssid": ssid})
        except Exception:
            pass

    if not aps and shutil.which("iw"):
        try:
            out = subprocess.check_output(
                ["iw", "dev", "wlan0", "scan", "dump"],
                timeout=4,
                stderr=subprocess.DEVNULL,
                text=True,
            )
            cur = None
            for line in out.splitlines():
                m_bss = re.match(r"^BSS\s+([0-9a-f:]{17})", line)
                if m_bss:
                    if cur and cur.get("mac"):
                        aps.append(cur)
                    cur = {"mac": m_bss.group(1).upper(), "rssi": -75, "ch": 0, "ssid": ""}
                elif cur:
                    s = line.strip()
                    if s.startswith("freq:"):
                        try:
                            cur["ch"] = _freq_to_channel(int(float(s.split()[1])))
                        except Exception:
                            pass
                    elif s.startswith("signal:"):
                        try:
                            cur["rssi"] = int(round(float(s.split()[1])))
                        except Exception:
                            pass
                    elif s.startswith("SSID:"):
                        cur["ssid"] = s[5:].strip()[:32]
            if cur and cur.get("mac"):
                aps.append(cur)
        except Exception:
            pass

    # Deduplicate by MAC, keep strongest RSSI first
    by_mac: Dict[str, Dict] = {}
    for ap in aps:
        mac = ap["mac"]
        if mac not in by_mac or ap["rssi"] > by_mac[mac]["rssi"]:
            by_mac[mac] = ap
    ranked = sorted(by_mac.values(), key=lambda x: x["rssi"], reverse=True)
    return ranked[:max_aps]


def get_wifi_rssi_dbm() -> int:
    try:
        with open("/proc/net/wireless", "r", encoding="utf-8") as f:
            for line in f:
                if "wlan0" in line:
                    parts = line.split()
                    if len(parts) >= 4:
                        val = float(parts[3].rstrip("."))
                        return int(round(val if val < 0 else (val - 256)))
    except Exception:
        pass
    return -55


def get_rpi_memory_bytes() -> Tuple[int, int]:
    """
    Returns (mem_available_bytes, mem_free_disk_cap_bytes) mapped cleanly into
    the dashboard's memory telemetry fields.
    """
    mem_avail = 0
    mem_total = 0
    try:
        with open("/proc/meminfo", "r", encoding="utf-8") as f:
            for line in f:
                if line.startswith("MemAvailable:"):
                    mem_avail = int(line.split()[1]) * 1024
                elif line.startswith("MemTotal:"):
                    mem_total = int(line.split()[1]) * 1024
    except Exception:
        pass
    # Clamp to signed 32-bit int ceiling (2,147,483,647) for PostgreSQL INTEGER column safety
    max_i32 = 2000000000
    return min(mem_avail, max_i32), min(mem_total, max_i32)


def get_cpu_temp_c() -> float:
    try:
        with open("/sys/class/thermal/thermal_zone0/temp", "r", encoding="utf-8") as f:
            return round(int(f.read().strip()) / 1000.0, 1)
    except Exception:
        return 0.0
