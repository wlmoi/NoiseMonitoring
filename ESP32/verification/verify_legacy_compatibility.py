"""Verify legacy New_Software compatibility & quantify intentional metrology corrections.

Reads New_Software/ (read-only) and compares against SUARA ESP32 C++ implementation
without mutating any legacy baseline files.
"""

from __future__ import annotations

import json
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REPO = ROOT.parent
sys.path.insert(0, str(ROOT / "verification"))

import iec_reference as ref  # noqa: E402


def main() -> int:
    legacy_dir = REPO / "New_Software"
    baseline_path = legacy_dir / "tests" / "fixtures" / "compatibility_baseline.json"
    baseline = json.loads(baseline_path.read_text(encoding="utf-8"))

    # 1. Quantify legacy C-weighting table error vs exact IEC 61672-1
    # Legacy C-weighting corrections from New_Software/main.py (captured in baseline)
    legacy_c_table = [
        -6.2, -4.4, -3.0, -2.0, -1.3, -0.8, -0.5, -0.3, -0.2, -0.1,
        0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0,
        0.0, 0.0, 0.0, -0.1, -0.2, -0.3, -0.5, -0.8, -1.3, -2.0, -3.0,
    ]
    bands = ref.one_third_octave_bands()
    c_diffs = []
    for idx, b in enumerate(bands):
        exact_c = float(b["c_weight_db"])
        diff = legacy_c_table[idx] - exact_c
        c_diffs.append({
            "nominal": b["nominal"],
            "exact_fc_hz": round(float(b["exact_fc_hz"]), 3),
            "legacy_c_db": legacy_c_table[idx],
            "iec_c_db": round(exact_c, 4),
            "legacy_err_db": round(diff, 4),
        })
    max_legacy_c_err = max(abs(x["legacy_err_db"]) for x in c_diffs)

    # 2. Quantify legacy 3.0103 dB peak-vs-RMS sensitivity bug
    # Legacy: MIC_REF_AMPL = 10^(-26/20) * (2^23 - 1) compared to RMS of 24-bit sine
    legacy_ref_ampl = (10.0 ** (-26.0 / 20.0)) * ((1 << 23) - 1)
    sine_94_rms_counts = (10.0 ** (-26.0 / 20.0)) * (1 << 23) / math.sqrt(2.0)
    legacy_measured_94 = 94.0 + 20.0 * math.log10(sine_94_rms_counts / legacy_ref_ampl)
    legacy_peak_rms_bug_db = legacy_measured_94 - 94.0  # ~ -3.0103 dB

    # 3. Quantify legacy fake silence output: 31 bands forced to 0.0 dB -> 10*log10(31) = +14.9136 dBZ
    legacy_fake_silence_dbz = 10.0 * math.log10(31.0)

    # 4. Verify all 31 legacy frequency keys exist in ESP32/components/telemetry/include/telemetry.h
    tel_h = (ROOT / "components" / "telemetry" / "include" / "telemetry.h").read_text(encoding="utf-8")
    missing_keys = [k for k in ref.LEGACY_31_KEYS if f'"{k}"' not in tel_h]
    has_legacy_topic = '"kebisingan/alat1"' in tel_h

    out = {
        "legacy_baseline_commit": baseline.get("commit"),
        "legacy_firmware_token_sha256": baseline.get("firmware_token_sha256"),
        "legacy_topic_preserved": has_legacy_topic,
        "legacy_31_keys_missing": missing_keys,
        "quantified_legacy_defects_corrected": {
            "peak_vs_rms_sensitivity_error_db": round(legacy_peak_rms_bug_db, 4),
            "legacy_c_weighting_max_error_db": round(max_legacy_c_err, 4),
            "legacy_c_weighting_20khz_error_db": c_diffs[-1]["legacy_err_db"],
            "legacy_fake_silence_band_sum_dbz": round(legacy_fake_silence_dbz, 4),
        },
        "c_weighting_comparison_tail": c_diffs[-6:],
    }
    out_path = ROOT / "evidence" / "legacy_compatibility_audit.json"
    out_path.write_text(json.dumps(out, indent=2), encoding="utf-8")
    print(json.dumps(out, indent=2))
    return 0 if (has_legacy_topic and not missing_keys) else 1


if __name__ == "__main__":
    sys.exit(main())
