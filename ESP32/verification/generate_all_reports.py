"""Master runner to generate all 42 verifier-owned reports from measured evidence."""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from generate_reports_part1 import EDGE_AI_PROTECTED, REPORTS, generate_part1, load_evidence
from generate_reports_part2 import generate_part2


def main() -> int:
    ev = load_evidence()
    generate_part1(ev)
    generate_part2(ev)

    all_reports = sorted(p.name for p in REPORTS.iterdir() if p.is_file())
    ai_present = sorted(EDGE_AI_PROTECTED & set(all_reports))
    verifier_present = sorted(set(all_reports) - EDGE_AI_PROTECTED)
    print(f"Total reports in ESP32/reports/: {len(all_reports)}")
    print(f"  Edge-AI preserved (untouched): {len(ai_present)} / {len(EDGE_AI_PROTECTED)}")
    print(f"  Verifier-generated reports   : {len(verifier_present)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
