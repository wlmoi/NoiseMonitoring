"""Run the available checks without touching hardware or writing outside New_Software."""

import os
from pathlib import Path
import subprocess
import sys
import shutil

ROOT = Path(__file__).resolve().parents[1]


def main():
    environment = os.environ.copy()
    environment["MPLCONFIGDIR"] = str(ROOT / ".cache/matplotlib")
    # Tests explicitly select extension profiles; never load an operator's live files.
    environment.pop("NOISE_CALIBRATION_PROFILE", None)
    environment.pop("NOISE_SOUNDSCAPE_FILE", None)
    commands = (
        ["-m", "ruff", "format", "--check", "."],
        ["-m", "ruff", "check", "."],
        ["-W", "error", "-m", "unittest", "discover", "-s", "tests", "-v"],
        [
            "-m",
            "compileall",
            "-q",
            "main.py",
            "octave_filter.py",
            "penjumlahan_log.py",
            "config",
            "hardware",
            "geolocation",
            "services",
            "core",
            "ui",
            "utils",
            "tests",
            "tools",
        ],
    )
    for arguments in commands:
        print("Running:", "python", *arguments, flush=True)
        result = subprocess.run([sys.executable, *arguments], cwd=ROOT, env=environment)
        if result.returncode:
            return result.returncode
    node = shutil.which("node")
    if node:
        for arguments in (["--check", "ui/soundscape.js"], ["tests/test_soundscape.js"]):
            result = subprocess.run([node, *arguments], cwd=ROOT, env=environment)
            if result.returncode:
                return result.returncode
    else:
        print(
            "Viewer JavaScript checks skipped: Node.js unavailable; run node tests/test_soundscape.js separately."
        )
    print("All available Python checks passed.")
    print("Type checking: no pre-existing checker/type configuration.")
    print(
        "Firmware build: requires the missing filter sources, ESP32 toolchain and board configuration."
    )
    print(
        "Physical hardware, live GPS/MQTT and separate browser frontend: manual verification required."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
