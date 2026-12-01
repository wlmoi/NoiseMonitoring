#!/usr/bin/env python3
"""Display the existing noise monitor's 31 processed MQTT bands in a terminal.

No measurement code changes or Python packages are required. Normal use needs
the mosquitto_sub command. --stdin reads newline-delimited JSON instead.
"""

import argparse
from datetime import datetime
import json
import math
import shutil
import subprocess
import sys


BANDS = (
    ("20", "freq_00020"), ("25", "freq_00025"),
    ("31.5", "freq_00031_5"), ("40", "freq_00040"),
    ("50", "freq_00050"), ("63", "freq_00063"),
    ("80", "freq_00080"), ("100", "freq_00100"),
    ("125", "freq_00125"), ("160", "freq_00160"),
    ("200", "freq_00200"), ("250", "freq_00250"),
    ("315", "freq_00315"), ("400", "freq_00400"),
    ("500", "freq_00500"), ("630", "freq_00630"),
    ("800", "freq_00800"), ("1000", "freq_01000"),
    ("1250", "freq_01250"), ("1600", "freq_01600"),
    ("2000", "freq_02000"), ("2500", "freq_02500"),
    ("3150", "freq_03150"), ("4000", "freq_04000"),
    ("5000", "freq_05000"), ("6300", "freq_06300"),
    ("8000", "freq_08000"), ("10000", "freq_10000"),
    ("12500", "freq_12500"), ("16000", "freq_16000"),
    ("20000", "freq_20000"),
)


def numeric(value):
    """Missing/invalid data must not become an apparent zero-dB measurement."""
    if isinstance(value, bool) or value is None:
        return None
    try:
        number = float(value)
    except (TypeError, ValueError, OverflowError):
        return None
    return number if math.isfinite(number) else None


def safe_label(value):
    return "".join(c for c in str(value) if c.isprintable())[:64]


def level(value):
    number = numeric(value)
    return "--" if number is None else "{:.2f}".format(number)


def format_table(data, received_at, columns=2):
    valid_count = sum(numeric(data.get(key)) is not None for _, key in BANDS)
    mode = numeric(data.get("calib_mode"))
    mode_text = {
        0: "normal / 60 analysis seconds per result",
        1: "calibration / 1 analysis second per result",
    }.get(mode, "unknown reporting mode")
    lines = [
        "ONE-THIRD-OCTAVE BANDS  |  {}".format(safe_label(data.get("no_dev", "device unknown"))),
        "Last received: {}".format(received_at),
        "Mode: {}".format(mode_text),
        "LAeq {} dBA   LCeq {} dBC   LZeq {} dBZ".format(
            level(data.get("leq_total_weighted_a")),
            level(data.get("leq_total_weighted_c")),
            level(data.get("leq_total")),
        ),
        "Band levels below are unweighted, as published by the Pi.",
        "",
    ]

    def row(item):
        frequency, key = item
        return "{:>8} Hz   {:>8} dB".format(frequency, level(data.get(key)))

    header = "Frequency        Level"
    if columns == 1:
        lines += [header, "-" * 27]
        lines += [row(item) for item in BANDS]
    else:
        half = (len(BANDS) + 1) // 2
        lines += ["{:<32}{}".format(header, header), "-" * 59]
        for index in range(half):
            right = row(BANDS[index + half]) if index + half < len(BANDS) else ""
            lines.append("{:<32}{}".format(row(BANDS[index]), right))
    lines += [
        "",
        "Valid bands: {}/31.  -- means missing or invalid, not zero.".format(valid_count),
        "Latest received values only. Wait for the next publish; Ctrl+C exits.",
    ]
    return "\n".join(lines)


def parse_message(raw):
    data = json.loads(raw)
    if not isinstance(data, dict):
        raise ValueError("Expected a JSON object.")
    if not any(key in data for _, key in BANDS):
        raise ValueError("Message has no recognized octave-band fields. Check the topic and publisher.")
    return data


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="localhost", help="MQTT broker (default: localhost)")
    parser.add_argument("--port", type=int, default=1883, help="MQTT port (default: 1883)")
    parser.add_argument("--topic", default="kebisingan/alat1", help="Existing publisher topic")
    parser.add_argument("--stdin", action="store_true", help="Read JSON lines from stdin instead of launching mosquitto_sub")
    parser.add_argument("--once", action="store_true", help="Exit after the first valid band message")
    parser.add_argument("--no-clear", action="store_true", help="Append tables instead of refreshing the terminal")
    parser.add_argument("--single-column", action="store_true", help="Show all 31 bands in one column")
    args = parser.parse_args(argv)
    if not 1 <= args.port <= 65535:
        parser.error("--port must be between 1 and 65535")

    child = None
    stream = sys.stdin
    seen = 0
    interactive = sys.stdout.isatty()
    columns = 1 if args.single_column or shutil.get_terminal_size((80, 24)).columns < 62 else 2
    try:
        if not args.stdin:
            executable = shutil.which("mosquitto_sub")
            if executable is None:
                print("mosquitto_sub was not found. On Raspberry Pi OS, install it with:\n"
                      "  sudo apt install mosquitto-clients", file=sys.stderr)
                return 2
            # Keep the microphone application's serial port untouched. A separate
            # MQTT subscription does not consume messages from other subscribers.
            child = subprocess.Popen(
                [executable, "-h", args.host, "-p", str(args.port),
                 "-t", args.topic, "-q", "1", "-R", "-F", "%p"],
                stdout=subprocess.PIPE, text=True, encoding="utf-8", errors="replace",
            )
            stream = child.stdout
            print("Waiting for processed bands on {}:{} / {} ...".format(args.host, args.port, args.topic), flush=True)
            print("Keep the measurement program running. Normal mode can take about a minute to publish.", flush=True)
        for raw in stream:
            if not raw.strip():
                continue
            try:
                data = parse_message(raw)
            except (ValueError, TypeError) as exc:
                print("Skipped message: {}".format(exc), file=sys.stderr)
                continue
            received = datetime.now().astimezone().isoformat(timespec="seconds")
            if interactive and not args.no_clear:
                print("\033[2J\033[H", end="")
            print(format_table(data, received, columns), flush=True)
            seen += 1
            if args.once:
                return 0
            if not interactive or args.no_clear:
                print(flush=True)
        if child is not None:
            code = child.wait()
            print("MQTT subscription ended (exit {}). Check the broker and its connection settings.".format(code), file=sys.stderr)
            return code if code else 1
        if not seen:
            print("No valid octave-band messages received.", file=sys.stderr)
            return 1
        return 0
    except KeyboardInterrupt:
        print("\nViewer stopped.")
        return 0
    except OSError as exc:
        print("Could not start or read the subscription: {}".format(exc), file=sys.stderr)
        return 2
    finally:
        if child is not None:
            if child.stdout is not None:
                child.stdout.close()
            if child.poll() is None:
                child.terminate()
                try:
                    child.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait()


if __name__ == "__main__":
    sys.exit(main())
