"""Package clean, self-contained ESP32/ deliverable into ESP32_SUARA_All_In_One.zip and verify contents."""

from __future__ import annotations

import os
import sys
import zipfile
from pathlib import Path

ESP32_ROOT = Path(__file__).resolve().parents[1]
REPO_ROOT = ESP32_ROOT.parent
ZIP_PATH = REPO_ROOT / "ESP32_SUARA_All_In_One.zip"

EXCLUDE_DIRS = {"__pycache__", ".pytest_cache", "build", "managed_components", "bin"}
EXCLUDE_EXTS = {".exe", ".o", ".obj", ".pyc", ".pyo", ".tmp", ".elf", ".map"}
EXCLUDE_FILES = {"sdkconfig", "sdkconfig.old", "sdkconfig.local"}


def main() -> int:
    if ZIP_PATH.exists():
        ZIP_PATH.unlink()

    file_count = 0
    total_raw = 0
    with zipfile.ZipFile(ZIP_PATH, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for dirpath, dirnames, filenames in os.walk(ESP32_ROOT):
            dirnames[:] = sorted(d for d in dirnames if d not in EXCLUDE_DIRS)
            for fname in sorted(filenames):
                p = Path(dirpath) / fname
                if p.suffix.lower() in EXCLUDE_EXTS or fname in EXCLUDE_FILES:
                    continue
                arcname = Path("ESP32") / p.relative_to(ESP32_ROOT)
                zf.write(p, arcname.as_posix())
                file_count += 1
                total_raw += p.stat().st_size

    # Verify ZIP integrity and key files
    with zipfile.ZipFile(ZIP_PATH, "r") as zf:
        bad = zf.testzip()
        if bad is not None:
            print(f"ERROR: Corrupted ZIP entry: {bad}")
            return 1
        names = set(zf.namelist())

    required_checks = [
        "ESP32/CMakeLists.txt",
        "ESP32/sdkconfig.defaults",
        "ESP32/partitions.csv",
        "ESP32/README.md",
        "ESP32/REFERENCES.md",
        "ESP32/main/main.cpp",
        "ESP32/main/suara_app.cpp",
        "ESP32/web/generated/web_assets_embed.h",
        "ESP32/docs/WIRING_DIAGRAM.svg",
        "ESP32/requirements/requirements.json",
        "ESP32/artifacts/suara_esp32s3.bin",
        "ESP32/artifacts/bootloader.bin",
        "ESP32/artifacts/partition-table.bin",
        "ESP32/artifacts/ota_data_initial.bin",
        "ESP32/artifacts/flasher_args.json",
        "ESP32/reports/FINAL_ACCEPTANCE_REPORT.md",
        "ESP32/reports/BUILD_REPORT.md",
        "ESP32/reports/BUILD_LOG.txt",
        "ESP32/reports/LINKER_MAP_ANALYSIS.md",
        "ESP32/reports/CLASSIFIER_COMPARISON.csv",
        "ESP32/reports/HARDWARE_FEASIBILITY_REPORT.md",
        "ESP32/tests/host/test_dsp_metrology.cpp",
        "ESP32/tests/host/test_platform_and_ai.cpp",
    ]
    missing = [r for r in required_checks if r not in names]
    zip_size = ZIP_PATH.stat().st_size
    print(f"Packaged {ZIP_PATH}: {file_count} files, {total_raw:,} B raw -> {zip_size:,} B ({zip_size/(1024*1024):.2f} MiB) compressed")
    if missing:
        print("MISSING REQUIRED ZIP ENTRIES:", missing)
        return 1
    print("ZIP integrity & required entry verification PASSED.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
