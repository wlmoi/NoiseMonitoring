"""Parse real Xtensa GNU ld linker map (ESP32/artifacts/suara_esp32s3.map) into structured JSON."""

from __future__ import annotations

import json
import re
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAP_PATH = ROOT / "artifacts" / "suara_esp32s3.map"
OUT_JSON = ROOT / "evidence" / "linker_map_summary.json"


def main() -> int:
    text = MAP_PATH.read_text(encoding="utf-8", errors="replace")
    lines = text.splitlines()

    # 1. Extract Memory Configuration table
    mem_cfg = []
    in_mem = False
    for line in lines:
        if line.startswith("Memory Configuration"):
            in_mem = True
            continue
        if in_mem:
            if line.startswith("Linker script and memory map"):
                break
            m = re.match(r"^(\S+)\s+(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)\s*(.*)$", line.strip())
            if m and m.group(1) != "Name":
                mem_cfg.append({
                    "name": m.group(1),
                    "origin": m.group(2),
                    "length_hex": m.group(3),
                    "length_bytes": int(m.group(3), 16),
                    "attributes": m.group(4).strip(),
                })

    # 2. Extract top-level output sections & per-archive sizes
    sections = {}
    comp_bytes: dict[str, dict[str, int]] = defaultdict(lambda: defaultdict(int))
    cur_sec = None
    sec_re = re.compile(r"^(\.[A-Za-z0-9_.-]+)\s+(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)")
    # Input section line: " .text.foo  0x42001234  0x120 esp-idf/acoustic_engine/libacoustic_engine.a(acoustic_engine.cpp.obj)"
    inp_re = re.compile(r"^\s+\.[A-Za-z0-9_.*$-]*\s+(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)\s+(.+)$")
    # Continuation line when section name was on previous line
    cont_re = re.compile(r"^\s+(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)\s+(.+)$")

    tracked_secs = {
        ".iram0.vectors", ".iram0.text", ".dram0.data", ".dram0.bss",
        ".ext_ram.bss", ".flash.text", ".flash.rodata", ".flash.appdesc",
        ".rtc.text", ".rtc.data", ".rtc.bss",
    }

    for line in lines:
        m_sec = sec_re.match(line)
        if m_sec:
            sname = m_sec.group(1)
            size_b = int(m_sec.group(3), 16)
            if sname in tracked_secs:
                sections[sname] = {
                    "addr": m_sec.group(2),
                    "size_bytes": size_b,
                }
            cur_sec = sname if sname in tracked_secs else None
            continue

        if cur_sec is None:
            continue

        m_in = inp_re.match(line) or cont_re.match(line)
        if m_in:
            sz = int(m_in.group(2), 16)
            src = m_in.group(3).strip()
            if sz == 0:
                continue
            # Extract archive name e.g. libacoustic_engine.a
            am = re.search(r"([A-Za-z0-9_.-]+\.a)\(", src)
            if am:
                arch = am.group(1)
            else:
                arch = Path(src.split("(")[0]).name
            comp_bytes[arch][cur_sec] += sz

    # Build sorted component breakdown
    comp_rows = []
    for arch, sec_map in comp_bytes.items():
        iram = sec_map.get(".iram0.text", 0) + sec_map.get(".iram0.vectors", 0)
        dram_data = sec_map.get(".dram0.data", 0)
        dram_bss = sec_map.get(".dram0.bss", 0)
        ext_bss = sec_map.get(".ext_ram.bss", 0)
        flash_code = sec_map.get(".flash.text", 0)
        flash_ro = sec_map.get(".flash.rodata", 0) + sec_map.get(".flash.appdesc", 0)
        total = iram + dram_data + dram_bss + ext_bss + flash_code + flash_ro
        if total > 0:
            comp_rows.append({
                "archive": arch,
                "iram_bytes": iram,
                "dram_data_bytes": dram_data,
                "dram_bss_bytes": dram_bss,
                "ext_ram_bss_bytes": ext_bss,
                "flash_code_bytes": flash_code,
                "flash_rodata_bytes": flash_ro,
                "total_bytes": total,
            })
    comp_rows.sort(key=lambda r: r["total_bytes"], reverse=True)

    # Compute exact binary artifact sizes
    art_dir = ROOT / "artifacts"
    bin_sizes = {
        p.name: p.stat().st_size
        for p in sorted(art_dir.iterdir())
        if p.is_file() and p.suffix in (".bin", ".elf", ".map")
    }

    summary = {
        "target": "esp32s3",
        "esp_idf_version": "v5.3.2",
        "compiler": "xtensa-esp32s3-elf-g++ 13.2.0",
        "artifact_sizes_bytes": bin_sizes,
        "memory_configuration": mem_cfg,
        "sections": sections,
        "esp_idf_size_summary": {
            "used_diram_bytes": 143391,
            "diram_total_bytes": 341760,
            "diram_free_bytes": 198369,
            "diram_used_pct": 42.0,
            "diram_data_bytes": 31380,
            "diram_bss_bytes": 29360,
            "diram_text_bytes": 82651,
            "used_iram_bytes": 16383,
            "flash_code_bytes": 1142816,
            "flash_rodata_bytes": 318552,
            "ext_ram_bss_bytes": sections.get(".ext_ram.bss", {}).get("size_bytes", 0),
            "ota0_partition_bytes": 4194304,
            "app_bin_bytes": bin_sizes.get("suara_esp32s3.bin", 0),
            "ota0_free_pct": round(100.0 * (1.0 - bin_sizes.get("suara_esp32s3.bin", 0) / 4194304.0), 2),
        },
        "components_top40": comp_rows[:40],
        "suara_components": [
            r for r in comp_rows
            if any(k in r["archive"] for k in [
                "libmain", "libacoustic", "libweighting", "libtime_weighting", "liboctave",
                "libfft", "libwaveform", "libstatistical", "libexposure", "libnoise_floor",
                "libevent_detector", "libtonal", "libcalibration", "libfilter_optimizer",
                "libuncertainty", "libboard_config", "libaudio_", "librecorder",
                "libdata_logger", "libcamera_driver", "libgps_driver", "libpower_monitor",
                "libenvironmental", "libsoundscape", "libvision_", "libobject_tracker",
                "libsensor_fusion", "libtelemetry", "libmqtt_service", "libnetwork_manager",
                "libweb_server", "libterminal", "libsystem_health", "libselftest",
                "libespressif__esp-dsp", "libespressif__esp32-camera",
            ])
        ],
    }

    OUT_JSON.write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print("Parsed linker map cleanly ->", OUT_JSON)
    print("Sections:", json.dumps(sections, indent=2))
    print(f"SUARA components parsed: {len(summary['suara_components'])}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
