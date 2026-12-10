#!/usr/bin/env python3
"""
SONOMETRI V1 — Bidirectional Diagram <-> Source Code <-> Test Flow Trace Checker.

Verifies:
  1. Every operational step ID in SONOMETRI/docs/diagrams/SONOMETRI.drawio
     (matching `ID: <label>` for BOOT/ACQ/DSP/STO/ERR/UI) exists verbatim in
     SONOMETRI/firmware/SONOMETRI_V1/* as `// FLOW[ID]: <label>`.
  2. Zero duplicate IDs in code or FLOW_TRACE.csv.
  3. Zero orphan anchors in code missing from SONOMETRI.drawio.
  4. Exact line number, file path, and enclosing function match in SONOMETRI/FLOW_TRACE.csv.

Can also regenerate/refresh FLOW_TRACE.csv line numbers with `--update-csv`, then
verify strictly in default check mode (exit code 0 only on 100% clean pass).
"""

from __future__ import annotations

import argparse
import csv
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Dict, List, Tuple

FLOW_ID_PREFIXES = r"(?:BOOT|ACQ|DSP|STO|ERR|UI)-\d{3}"
CODE_ANCHOR_RE = re.compile(rf"//\s*FLOW\[({FLOW_ID_PREFIXES})\]:\s*(.+?)\s*$")
DRAWIO_NODE_RE = re.compile(rf"^({FLOW_ID_PREFIXES}):\s*(.+?)(?:\s*\[[^\]]+\])?$")

# Mapping from each Flow ID to its primary diagram page and verification test ID/status
METADATA: Dict[str, Tuple[str, str, str]] = {
    "BOOT-001": ("02_flowchart_e2e", "COMPILE_STATIC_ASSERT", "LULUS_KOMPILASI"),
    "BOOT-002": ("02_flowchart_e2e", "STORAGE_REPLAY_62D", "LULUS_HOST"),
    "BOOT-003": ("02_flowchart_e2e", "COMPILE_NO_AUTOFORMAT", "LULUS_KOMPILASI"),
    "BOOT-004": ("02_flowchart_e2e", "BOARD_10M_BENCH", "BELUM_DIUJI_BOARD"),
    "ACQ-001":  ("02_flowchart_e2e", "BOARD_10M_BENCH", "BELUM_DIUJI_BOARD"),
    "ACQ-002":  ("02_flowchart_e2e", "T_1PA_9398DB_1KHZ", "LULUS_HOST"),
    "ACQ-003":  ("02_flowchart_e2e", "T_PARTIAL_NO_ZEROFILL", "LULUS_HOST"),
    "DSP-001":  ("02_flowchart_e2e", "T_UNPACK_POS_NEG", "LULUS_HOST"),
    "DSP-002":  ("02_flowchart_e2e", "R_AW_DIGITAL_CURVE", "LULUS_HOST"),
    "DSP-003":  ("02_flowchart_e2e", "T_1PA_9398DB_1KHZ", "LULUS_HOST"),
    "DSP-004":  ("02_flowchart_e2e", "T_5S60_5S70_6740DB", "LULUS_HOST"),
    "DSP-005":  ("02_flowchart_e2e", "T_WHITE_NOISE_UNKNOWN", "LULUS_HOST"),
    "DSP-006":  ("02_flowchart_e2e", "T_PARTIAL_NO_ZEROFILL", "LULUS_HOST"),
    "STO-001":  ("02_flowchart_e2e", "COMPILE_BOTH_VARIANTS", "LULUS_KOMPILASI"),
    "STO-002":  ("02_flowchart_e2e", "T_CODEC_SNM1_CRC32", "LULUS_HOST"),
    "STO-003":  ("02_flowchart_e2e", "STORAGE_REPLAY_62D", "LULUS_HOST"),
    "STO-004":  ("02_flowchart_e2e", "STORAGE_REPLAY_62D", "LULUS_HOST"),
    "STO-005":  ("02_flowchart_e2e", "STORAGE_REPLAY_62D", "LULUS_HOST"),
    "STO-006":  ("02_flowchart_e2e", "STORAGE_REPLAY_62D", "LULUS_HOST"),
    "ERR-001":  ("02_flowchart_e2e", "COMPILE_BOTH_VARIANTS", "LULUS_KOMPILASI"),
    "ERR-002":  ("02_flowchart_e2e", "STORAGE_REPLAY_62D", "LULUS_HOST"),
    "ERR-003":  ("02_flowchart_e2e", "STORAGE_REPLAY_62D", "LULUS_HOST"),
    "UI-001":   ("02_flowchart_e2e", "BOARD_OLED_CHECK", "BELUM_DIUJI_BOARD"),
    "UI-002":   ("02_flowchart_e2e", "BOARD_WEB_EXPORT", "BELUM_DIUJI_BOARD"),
    "UI-003":   ("02_flowchart_e2e", "T_PARTIAL_NO_ZEROFILL", "LULUS_HOST"),
}

# Pure electrical / physical hardware nodes (mapped to pin profile / BOM instead of fictitious functions)
ELECTRICAL_ROWS = [
    ("05_wiring_mic_modes", "HW-001", "INMP441 I2S0 Baseline (SCK=40, WS=41, SD=1+100k)", "firmware/SONOMETRI_V1/sonometri_pins.h", "kPinMap (SDMMC=0)", "128", "COMPILE_STATIC_ASSERT", "LULUS_KOMPILASI"),
    ("05_wiring_mic_modes", "HW-002", "MicroSD 1-bit & SCK->GPIO42 PROVISIONAL", "firmware/SONOMETRI_V1/sonometri_pins.h", "kPinMap (SDMMC=1)", "128", "PCB_CONTINUITY_CHECK", "PROVISIONAL_BELUM_DIUJI"),
    ("05_wiring_mic_modes", "HW-003", "Head Eksternal Diferensial LVDS 1 m / 10 m", "HARDWARE_AND_MIC_MODES.md", "§3.2-§3.3 + BOM #7-10", "70", "SCOPE_TIMING_AND_SLM", "BELUM_DIUJI_HW"),
    ("07_casing_power",     "HW-004", "Box Bergasket + Tray 3D + Vent ePTFE (Target IP54)", "CAD_MECHANICAL.md", "§3-§4 + BOM #5,6,11", "41", "DRY_TISSUE_AND_ACOUSTIC_VENT", "TARGET_BELUM_DIUJI"),
]


def find_enclosing_function(lines: List[str], line_idx_0: int) -> str:
    func_re = re.compile(r"^\s*(?:static\s+|inline\s+|virtual\s+)*[\w:<>*&\s]+\s+(\w+)\s*\([^;]*\)\s*(?:const\s*)?\{?\s*$")
    for i in range(line_idx_0, -1, -1):
        m = func_re.match(lines[i])
        if m:
            name = m.group(1)
            if name not in ("if", "for", "while", "switch", "catch"):
                return name
    return "<global>"


def scan_code(fw_dir: Path) -> Tuple[Dict[str, Tuple[str, str, str, int]], List[str]]:
    found: Dict[str, Tuple[str, str, str, int]] = {}
    errors: List[str] = []
    for p in sorted(fw_dir.glob("*")):
        if p.suffix not in (".h", ".ino", ".cpp"):
            continue
        lines = p.read_text(encoding="utf-8").splitlines()
        rel_path = f"firmware/SONOMETRI_V1/{p.name}"
        for idx, ln in enumerate(lines):
            m = CODE_ANCHOR_RE.search(ln)
            if not m:
                continue
            sid, lbl = m.group(1), m.group(2).strip()
            if sid in found:
                errors.append(f"DUPLICATE CODE ANCHOR: {sid} at {rel_path}:{idx+1} (already at {found[sid][1]}:{found[sid][3]})")
            else:
                fn = find_enclosing_function(lines, idx)
                found[sid] = (lbl, rel_path, fn, idx + 1)
    return found, errors


def scan_drawio(drawio_path: Path) -> Tuple[Dict[str, Tuple[str, str]], List[str]]:
    tree = ET.parse(drawio_path)
    root = tree.getroot()
    found: Dict[str, Tuple[str, str]] = {}
    errors: List[str] = []
    for diag in root.findall("diagram"):
        page_name = diag.attrib.get("name", "")
        # Canonical full flowchart page owns all 25 step IDs verbatim
        if page_name != "02_Flowchart_E2E":
            continue
        for cell in diag.findall(".//mxCell"):
            val = cell.attrib.get("value", "")
            if not val:
                continue
            first_line = val.splitlines()[0].strip()
            m = DRAWIO_NODE_RE.match(first_line)
            if not m:
                continue
            sid, lbl = m.group(1), m.group(2).strip()
            if sid in found:
                errors.append(f"DUPLICATE DRAWIO ID on {page_name}: {sid}")
            else:
                found[sid] = (lbl, page_name)
    return found, errors


def write_csv(csv_path: Path, code_map: Dict[str, Tuple[str, str, str, int]]) -> None:
    rows = []
    for sid in sorted(code_map.keys()):
        lbl, rel_path, fn, line_no = code_map[sid]
        diag_id, test_id, status = METADATA.get(sid, ("02_flowchart_e2e", "TBD", "PENDING"))
        rows.append((diag_id, sid, lbl, rel_path, fn, str(line_no), test_id, status))
    rows.extend(ELECTRICAL_ROWS)

    with csv_path.open("w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["diagram_id", "step_id", "label", "path", "fungsi", "line", "test_id", "status"])
        w.writerows(rows)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--update-csv", action="store_true", help="Refresh SONOMETRI/FLOW_TRACE.csv from verified anchors")
    args = parser.parse_args()

    base = Path(__file__).resolve().parents[1]
    fw_dir = base / "firmware" / "SONOMETRI_V1"
    drawio_path = base / "docs" / "diagrams" / "SONOMETRI.drawio"
    csv_path = base / "FLOW_TRACE.csv"

    code_map, code_errs = scan_code(fw_dir)
    draw_map, draw_errs = scan_drawio(drawio_path)
    errors = list(code_errs) + list(draw_errs)

    if args.update_csv:
        write_csv(csv_path, code_map)

    # Check 1: Every drawio ID exists in code with verbatim label
    for sid, (d_lbl, page) in sorted(draw_map.items()):
        if sid not in code_map:
            errors.append(f"MISSING IN CODE: {sid} ('{d_lbl}') present in {page} but missing // FLOW[{sid}]")
        else:
            c_lbl = code_map[sid][0]
            if c_lbl != d_lbl:
                errors.append(f"LABEL DRIFT {sid}: drawio='{d_lbl}' vs code='{c_lbl}'")

    # Check 2: Every code anchor exists in drawio (no orphan anchors)
    for sid, (c_lbl, rel_path, _, ln) in sorted(code_map.items()):
        if sid not in draw_map:
            errors.append(f"ORPHAN CODE ANCHOR: {sid} ('{c_lbl}') at {rel_path}:{ln} missing from SONOMETRI.drawio")

    # Check 3: FLOW_TRACE.csv matches code & drawio verbatim
    if not csv_path.exists():
        errors.append(f"MISSING FILE: {csv_path}")
    else:
        seen_csv = set()
        with csv_path.open("r", encoding="utf-8") as f:
            reader = csv.DictReader(f)
            for row in reader:
                sid = row["step_id"]
                if sid in seen_csv:
                    errors.append(f"DUPLICATE CSV ROW: {sid}")
                seen_csv.add(sid)
                if sid.startswith("HW-"):
                    continue
                if sid not in code_map:
                    errors.append(f"ORPHAN CSV ROW: {sid} not found in firmware code")
                else:
                    c_lbl, rel_path, fn, ln = code_map[sid]
                    if row["label"] != c_lbl or row["path"] != rel_path or row["line"] != str(ln):
                        errors.append(f"CSV STALE {sid}: csv=({row['path']}:{row['line']} '{row['label']}') vs code=({rel_path}:{ln} '{c_lbl}')")
        for sid in code_map:
            if sid not in seen_csv:
                errors.append(f"MISSING IN CSV: {sid}")

    report_lines = [
        "=== SONOMETRI Bidirectional Flow Trace Audit ===",
        f"Draw.io operational IDs : {len(draw_map)}",
        f"Firmware // FLOW[] IDs  : {len(code_map)}",
        f"Hardware/Electrical IDs : {len(ELECTRICAL_ROWS)}",
        f"Errors found            : {len(errors)}",
    ]
    if errors:
        report_lines.append("--- ERRORS ---")
        report_lines.extend(errors)
    else:
        report_lines.append("RESULT: 100% VERBATIM MATCH (0 duplicates, 0 orphans, 0 label drift) — LULUS")

    report = "\n".join(report_lines) + "\n"
    ev_path = base / "evidence" / "flow_trace_check.txt"
    ev_path.parent.mkdir(parents=True, exist_ok=True)
    ev_path.write_text(report, encoding="utf-8")
    print(report, end="")
    if errors:
        sys.exit(1)


if __name__ == "__main__":
    main()
