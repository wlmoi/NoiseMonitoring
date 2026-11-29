"""Generate deterministic independent verification fixtures in ESP32/tests/fixtures/."""

from __future__ import annotations

import csv
import json
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "verification"))

import iec_reference as ref  # noqa: E402


def main() -> None:
    out_dir = Path(__file__).resolve().parent
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. Exact 31-band IEC 61260-1 base-10 reference table + IEC 61672-1 A/C/Z weights
    bands = ref.one_third_octave_bands()
    with open(out_dir / "iec_31band_reference.json", "w", encoding="utf-8") as f:
        json.dump(
            {
                "standard_note": "Exact analytical IEC 61672-1 pole-zero weighting & IEC 61260-1 base-10 G=10^(3/10) center frequencies.",
                "p0_pa": ref.P0_PA,
                "fs_hz": ref.FS_DEFAULT,
                "bands": bands,
            },
            f,
            indent=2,
        )

    # 2. Synthetic frequency-response calibration fixture (simulating INMP441 + enclosure tilt)
    # Realistic smooth curve within [-5.0, +4.5] dB across 63 Hz - 8 kHz for Mode C verification
    cal_points = [
        (63.0, -3.2),
        (80.0, -2.1),
        (100.0, -1.3),
        (125.0, -0.7),
        (160.0, -0.3),
        (200.0, -0.1),
        (250.0, 0.0),
        (315.0, 0.0),
        (400.0, 0.1),
        (500.0, 0.1),
        (630.0, 0.0),
        (800.0, 0.0),
        (1000.0, 0.0),
        (1250.0, 0.2),
        (1600.0, 0.4),
        (2000.0, 0.8),
        (2500.0, 1.3),
        (3150.0, 2.0),
        (4000.0, 2.8),
        (5000.0, 3.4),
        (6300.0, 3.1),
        (8000.0, 1.8),
        (10000.0, -0.5),
        (12500.0, -2.5),
    ]
    with open(out_dir / "synthetic_mic_response_fixture.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["frequency_hz", "measured_error_db", "reference_spl_db", "device_spl_db"])
        for freq, err in cal_points:
            w.writerow([f"{freq:.1f}", f"{err:.3f}", "94.000", f"{94.0 + err:.3f}"])

    # 3. Legacy compatibility reference summary (read-only snapshot from New_Software)
    legacy_path = ROOT.parent / "New_Software" / "tests" / "fixtures" / "compatibility_baseline.json"
    legacy_meta = {}
    if legacy_path.exists():
        with open(legacy_path, "r", encoding="utf-8") as f:
            data = json.load(f)
        legacy_meta = {
            "source_file": str(legacy_path),
            "commit": data.get("commit"),
            "firmware_token_sha256": data.get("firmware_token_sha256"),
            "legacy_mqtt_topic": "kebisingan/alat1",
            "legacy_frequency_keys_count": len(ref.LEGACY_31_KEYS),
            "legacy_frequency_keys": list(ref.LEGACY_31_KEYS),
            "intentional_corrections": [
                "Primary LAeq/LZeq/LCeq computed via independent continuous broadband A/C/Z filters instead of summing 1/3-octave bands.",
                "Peak vs RMS dBFS conversion explicitly verified (eliminating potential 3.0103 dB error from mixing peak amplitude 2^23-1 with RMS sensitivity).",
                "Continuous filter state preservation across streaming blocks and shared multirate decimators (eliminating block boundary discontinuities and isolated-window resampling).",
                "Eliminated fake 0.0 dB output on silence/invalid frames; emits NaN internally and JSON null externally with explicit QualityFlags.",
                "Removed hardcoded localhost MQTT broker and duplicate calibration gain application; added CRC32-protected calibration profiles with rollback.",
                "Added Fast/Slow exponential time weightings, time-domain LCpeak, LAE, histogram percentiles, FFT/PSD, GUM uncertainty, and WAV recorder."
            ],
        }
    with open(out_dir / "legacy_compatibility_reference.json", "w", encoding="utf-8") as f:
        json.dump(legacy_meta, f, indent=2)

    print("Generated verification fixtures in", out_dir)


if __name__ == "__main__":
    main()
