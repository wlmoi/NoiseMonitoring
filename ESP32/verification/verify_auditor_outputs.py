"""Deep validation of auditor requirements, standards, SVG wiring diagram, and GPIO matrix."""
import csv
import json
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(r"d:\NoiseMonitoring\NoiseMonitoring\ESP32")
errors = []

for jf in [
    "requirements/requirements.json",
    "requirements/standards_registry.json",
    "requirements/acceptance_criteria.json",
]:
    p = ROOT / jf
    try:
        data = json.loads(p.read_text(encoding="utf-8"))
        print(f"[OK] {jf}: keys={list(data.keys()) if isinstance(data, dict) else len(data)}")
    except Exception as e:
        errors.append(f"{jf}: JSON parse error: {e}")

for cf in [
    "requirements/traceability_matrix.csv",
    "docs/GPIO_CONFLICT_MATRIX.csv",
]:
    p = ROOT / cf
    try:
        with p.open("r", encoding="utf-8", newline="") as f:
            rows = list(csv.reader(f))
        print(f"[OK] {cf}: {len(rows)-1} data rows, header={rows[0]}")
        if len(rows) < 2:
            errors.append(f"{cf}: empty CSV")
    except Exception as e:
        errors.append(f"{cf}: CSV error: {e}")

svg_p = ROOT / "docs" / "WIRING_DIAGRAM.svg"
try:
    tree = ET.parse(svg_p)
    root = tree.getroot()
    print(f"[OK] WIRING_DIAGRAM.svg: tag={root.tag}, size={svg_p.stat().st_size} B, children={len(list(root))}")
except Exception as e:
    errors.append(f"WIRING_DIAGRAM.svg: XML parse error: {e}")

# Verify no false Class 1 certification claims in docs
for md in sorted((ROOT / "docs").glob("*.md")):
    txt = md.read_text(encoding="utf-8", errors="replace")
    if "Class 1 Certified" in txt and "NOT" not in txt and "never" not in txt.lower():
        errors.append(f"{md.name}: suspicious 'Class 1 Certified' phrase")

if errors:
    print("ERRORS:", errors)
    raise SystemExit(1)
print("ALL AUDITOR STRUCTURAL CHECKS PASSED.")
