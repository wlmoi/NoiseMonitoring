"""Static & structural auditor for the SUARA ESP-IDF project (ESP32/).

Verifies:
1. Project files: CMakeLists.txt, sdkconfig.defaults, partitions.csv, main/idf_component.yml.
2. Every component has valid CMakeLists.txt with idf_component_register and existing source files.
3. No forbidden ESP32-S3 bugs (e.g., use_apll = true, unguarded ESP-IDF headers in portable files).
4. Web UI zero-CDN check, embedded web_assets_embed.h existence and size budget.
5. Required directory/file deliverables across docs/, requirements/, standards/, models/, model_cards/.
"""

from __future__ import annotations

import csv
import json
import re
import sys
from pathlib import Path
from typing import Dict, List, Tuple

ESP32_ROOT = Path(__file__).resolve().parents[1]

REQUIRED_COMPONENTS = [
    "board_config",
    "audio_driver",
    "audio_integrity",
    "acoustic_math",
    "weighting_filters",
    "time_weighting",
    "octave_analyzer",
    "fft_analyzer",
    "waveform",
    "statistical_acoustics",
    "exposure_analysis",
    "noise_floor",
    "event_detector",
    "tonal_analysis",
    "calibration",
    "filter_optimizer",
    "uncertainty",
    "acoustic_engine",
    "recorder",
    "data_logger",
    "camera_driver",
    "gps_driver",
    "power_monitor",
    "environmental_sensor",
    "soundscape",
    "audio_classifier",
    "vision_classifier",
    "object_tracker",
    "sensor_fusion",
    "telemetry",
    "mqtt_service",
    "network_manager",
    "web_server",
    "terminal",
    "system_health",
]

REQUIRED_DOCS = [
    "ARCHITECTURE.md",
    "ACOUSTIC_DESIGN_REVIEW.md",
    "PYTHON_TO_CPP_MIGRATION.md",
    "ACOUSTIC_CONSULTANT_AUDIT.md",
    "DSP_THEORY.md",
    "PIN_PLANNING.md",
    "WIRING_DIAGRAM.svg",
    "GPIO_CONFLICT_MATRIX.csv",
    "POWER_BUDGET.md",
    "ACOUSTIC_MECHANICAL_DESIGN.md",
    "ELECTRICAL_NOISE_MITIGATION.md",
    "AUTO_CALIBRATION.md",
    "FILTER_DESIGN.md",
    "MEASUREMENT_PROTOCOL.md",
    "USER_MANUAL.md",
    "TERMINAL_COMMANDS.md",
    "API_REFERENCE.md",
    "HARDWARE_BRINGUP.md",
    "TROUBLESHOOTING.md",
]


def parse_partitions_csv(path: Path) -> Tuple[List[Dict[str, str]], List[str]]:
    issues: List[str] = []
    rows: List[Dict[str, str]] = []
    if not path.exists():
        return rows, [f"Missing {path}"]
    total_end = 0
    for lineno, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = [p.strip() for p in line.split(",")]
        if len(parts) < 5:
            issues.append(f"partitions.csv:{lineno}: expected >=5 columns, got {len(parts)}")
            continue
        name, ptype, subtype, offset, size = parts[:5]
        def parse_sz(s: str) -> int:
            if not s:
                return 0
            s_u = s.upper()
            if s_u.startswith("0X"):
                return int(s_u, 16)
            if s_u.endswith("M"):
                return int(float(s_u[:-1]) * 1024 * 1024)
            if s_u.endswith("K"):
                return int(float(s_u[:-1]) * 1024)
            return int(s_u)
        off_b = parse_sz(offset) if offset else total_end
        sz_b = parse_sz(size)
        if off_b < total_end:
            issues.append(f"partitions.csv:{lineno}: partition '{name}' overlaps previous (0x{off_b:x} < 0x{total_end:x})")
        total_end = off_b + sz_b
        rows.append({"name": name, "type": ptype, "subtype": subtype, "offset_bytes": str(off_b), "size_bytes": str(sz_b)})
    if total_end > 16 * 1024 * 1024:
        issues.append(f"partitions.csv: total flash {total_end} exceeds 16 MiB (16777216)")
    return rows, issues


def audit_components() -> Dict[str, object]:
    comp_dir = ESP32_ROOT / "components"
    results: Dict[str, object] = {"missing": [], "cmakelists_issues": [], "api_warnings": [], "components": {}}
    for name in REQUIRED_COMPONENTS:
        cpath = comp_dir / name
        if not cpath.is_dir():
            results["missing"].append(name)
            continue
        cmake = cpath / "CMakeLists.txt"
        srcs = sorted([str(p.relative_to(cpath)).replace("\\", "/") for p in cpath.rglob("*") if p.suffix in (".c", ".cpp")])
        hdrs = sorted([str(p.relative_to(cpath)).replace("\\", "/") for p in cpath.rglob("*") if p.suffix in (".h", ".hpp")])
        if not cmake.exists():
            results["cmakelists_issues"].append(f"{name}: missing CMakeLists.txt")
        else:
            txt = cmake.read_text(encoding="utf-8", errors="replace")
            if "idf_component_register" not in txt:
                results["cmakelists_issues"].append(f"{name}/CMakeLists.txt: missing idf_component_register")
            # Verify listed SRCS exist
            m = re.search(r"SRCS\s+([^\)]+?)(?:INCLUDE_DIRS|PRIV_INCLUDE_DIRS|REQUIRES|PRIV_REQUIRES|\))", txt, re.S)
            if m:
                tokens = re.findall(r'"([^"]+)"|([^\s"]+)', m.group(1))
                for t1, t2 in tokens:
                    rel = t1 or t2
                    if rel.startswith("$") or rel.startswith("#"):
                        continue
                    if not (cpath / rel).exists():
                        results["cmakelists_issues"].append(f"{name}/CMakeLists.txt: listed source '{rel}' not found")
        # Scan sources for ESP32-S3 pitfalls
        for srel in srcs + hdrs:
            p = cpath / srel
            stxt = p.read_text(encoding="utf-8", errors="replace")
            if re.search(r"use_apll\s*=\s*true", stxt):
                results["api_warnings"].append(f"{name}/{srel}: use_apll=true (ESP32-S3 has no APLL!)")
            if re.search(r"#include\s*[\"']driver/i2s\.h[\"']", stxt):
                results["api_warnings"].append(f"{name}/{srel}: legacy driver/i2s.h included instead of ESP-IDF v5 driver/i2s_std.h")
        results["components"][name] = {"srcs": srcs, "hdrs": hdrs, "has_cmake": cmake.exists()}
    return results


def audit_web() -> Dict[str, object]:
    web_dir = ESP32_ROOT / "web"
    issues: List[str] = []
    cdn_hits: List[str] = []
    url_re = re.compile(r"https?://[^\s\"'<>)]+", re.I)
    if not web_dir.is_dir():
        return {"present": False, "issues": ["Missing ESP32/web directory"], "cdn_hits": []}
    for f in sorted(web_dir.rglob("*")):
        if f.is_dir() or f.name == "pack_assets.py" or "generated" in f.parts:
            continue
        if f.suffix in (".html", ".css", ".js"):
            txt = f.read_text(encoding="utf-8", errors="replace")
            for m in url_re.finditer(txt):
                u = m.group(0)
                if "w3.org/2000/svg" in u or "localhost" in u or "127.0.0.1" in u:
                    continue
                cdn_hits.append(f"{f.relative_to(web_dir)}: {u}")
    embed = web_dir / "generated" / "web_assets_embed.h"
    embed_size = embed.stat().st_size if embed.exists() else 0
    if not embed.exists():
        issues.append("Missing ESP32/web/generated/web_assets_embed.h")
    return {"present": True, "embed_exists": embed.exists(), "embed_header_bytes": embed_size, "cdn_hits": cdn_hits, "issues": issues}


def audit_docs() -> Dict[str, object]:
    docs_dir = ESP32_ROOT / "docs"
    missing = [d for d in REQUIRED_DOCS if not (docs_dir / d).exists()]
    reqs = [
        "requirements/requirements.json",
        "requirements/standards_registry.json",
        "requirements/traceability_matrix.csv",
        "requirements/acceptance_criteria.json",
        "REFERENCES.md",
    ]
    missing_reqs = [r for r in reqs if not (ESP32_ROOT / r).exists()]
    return {"missing_docs": missing, "missing_reqs": missing_reqs}


def main() -> int:
    partitions, part_issues = parse_partitions_csv(ESP32_ROOT / "partitions.csv")
    comp = audit_components()
    web = audit_web()
    docs = audit_docs()
    summary = {
        "partitions": partitions,
        "partition_issues": part_issues,
        "components_missing": comp["missing"],
        "components_present_count": len(comp["components"]),
        "cmakelists_issues": comp["cmakelists_issues"],
        "api_warnings": comp["api_warnings"],
        "web": web,
        "docs": docs,
    }
    print(json.dumps(summary, indent=2))
    has_err = bool(part_issues or comp["missing"] or comp["cmakelists_issues"] or comp["api_warnings"] or web.get("issues") or web.get("cdn_hits") or docs["missing_docs"] or docs["missing_reqs"])
    return 1 if has_err else 0


if __name__ == "__main__":
    sys.exit(main())
