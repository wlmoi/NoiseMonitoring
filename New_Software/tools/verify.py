"""Run the available checks without touching hardware or writing outside New_Software."""

import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def main():
    environment = os.environ.copy()
    environment["MPLCONFIGDIR"] = str(ROOT / ".cache/matplotlib")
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
