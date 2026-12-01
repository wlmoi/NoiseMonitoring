"""Optional, privacy-preserving acoustic cell records from real measurements and fresh GPS."""

import json
import math
from pathlib import Path
import re
import time
import uuid

from config.telemetry import FREQUENCY_KEYS

# Approximately 222 m north/south. Never export a more precise location than a cell.
CELL_DEGREES = 0.002
MAX_FIX_AGE_SEC = 15.0


class SoundscapeError(ValueError):
    """Invalid coarse measurement record; exception messages contain no raw data."""


def coarse_cell(latitude, longitude):
    if not (
        math.isfinite(latitude)
        and math.isfinite(longitude)
        and -90 <= latitude <= 90
        and -180 <= longitude <= 180
    ):
        raise SoundscapeError("Invalid mapping fix")
    row = min(math.floor(latitude / CELL_DEGREES), 44999)
    column = min(math.floor(longitude / CELL_DEGREES), 89999)
    return row, column


def cell_center(row, column):
    return round((row + 0.5) * CELL_DEGREES, 3), round((column + 0.5) * CELL_DEGREES, 3)


class SoundscapeRecorder:
    """One coarse JSONL record per result; never persists an exact GPS fix or raw audio.

    Called only when explicitly enabled. Calibration-mode, invalid/stale fixes,
    delayed results and potentially clipped data are excluded from field mapping.
    One minute represents a stationary survey interval, not a tracked route.
    """

    def __init__(self, path, get_fix, clock=time.time):
        self.path = Path(path)
        self.get_fix = get_fix
        self.clock = clock
        self.session = uuid.uuid4().hex
        self.last_key = None

    def __call__(self, result, payload):
        if payload["calib_mode"] != 0:
            return False
        fix = self.get_fix()
        latitude, longitude, valid, fix_time = fix
        if not valid or not math.isfinite(fix_time):
            return False
        now = self.clock()
        end = result.get("_measurement_end_unix")
        duration = result.get("_measurement_duration_sec")
        if (
            not isinstance(end, (int, float))
            or not math.isfinite(end)
            or not isinstance(duration, (int, float))
            or not 0 < duration <= 60
            or not 0 <= now - end <= MAX_FIX_AGE_SEC
            or not 0 <= now - fix_time <= MAX_FIX_AGE_SEC
            or abs(end - fix_time) > MAX_FIX_AGE_SEC
        ):
            return False
        if result.get("_potentially_clipped", False):
            return False
        row, column = coarse_cell(latitude, longitude)
        sequence = payload["tanda"]
        if isinstance(sequence, bool) or not isinstance(sequence, int) or sequence < 0:
            raise SoundscapeError("Invalid measurement sequence")
        key = (payload["no_dev"], sequence)
        if key == self.last_key:
            return False
        if not isinstance(payload["no_dev"], str) or not re.fullmatch(
            r"[A-Za-z0-9_-]{1,64}", payload["no_dev"]
        ):
            raise SoundscapeError("Invalid device identifier")
        levels = {
            channel: float(payload[field])
            for channel, field in [
                ("A", "leq_total_weighted_a"),
                ("C", "leq_total_weighted_c"),
                ("Z", "leq_total"),
            ]
        }
        bands = [float(payload[key]) for key in FREQUENCY_KEYS]
        if not all(
            math.isfinite(value) and abs(value) <= 200 for value in [*levels.values(), *bands]
        ):
            raise SoundscapeError("Invalid measurement levels")
        status = result.get("_calibration_status", "legacy_unverified")
        if status not in {
            "profile_applied",
            "legacy_unverified",
            "profile_bypassed_gain",
            "profile_bypassed_range",
            "mixed_unverified",
            "calibration_mode",
        }:
            status = "legacy_unverified"
        if status == "calibration_mode":
            return False
        record = {
            "schema_version": 1,
            "session": self.session,
            "device": payload["no_dev"],
            "sequence": sequence,
            "end_unix": end,
            "duration_sec": duration,
            "cell_row": row,
            "cell_column": column,
            "levels_db": levels,
            "bands_db": bands,
            "calibration_status": status,
            "survey_assumption": "stationary_interval",
        }
        self.path.parent.mkdir(parents=True, exist_ok=True)
        # Short append at result cadence; no long-lived descriptor or extra network request.
        with self.path.open("a", encoding="utf-8") as stream:
            stream.write(json.dumps(record, allow_nan=False, separators=(",", ":")) + "\n")
        self.last_key = key
        return True


def validate_record(record):
    """Whitelist records before rendering; exact coordinates cannot enter the HTML."""
    try:
        if record.get("schema_version") != 1:
            raise SoundscapeError("Unsupported mapping record")
        row, column = record["cell_row"], record["cell_column"]
        if (
            isinstance(row, bool)
            or isinstance(column, bool)
            or not isinstance(row, int)
            or not isinstance(column, int)
            or not -45000 <= row <= 44999
            or not -90000 <= column <= 89999
        ):
            raise SoundscapeError("Invalid mapping cell")
        duration, end = record["duration_sec"], record["end_unix"]
        if (
            isinstance(duration, bool)
            or isinstance(end, bool)
            or not math.isfinite(duration)
            or not 0 < duration <= 60
            or not math.isfinite(end)
        ):
            raise SoundscapeError("Invalid mapping time")
        levels = {key: float(record["levels_db"][key]) for key in ("A", "C", "Z")}
        bands = [float(value) for value in record["bands_db"]]
        if len(bands) != len(FREQUENCY_KEYS) or not all(
            math.isfinite(v) and abs(v) <= 200 for v in [*levels.values(), *bands]
        ):
            raise SoundscapeError("Invalid mapping spectrum")
        device = record["device"]
        if not isinstance(device, str) or not re.fullmatch(r"[A-Za-z0-9_-]{1,64}", device):
            raise SoundscapeError("Invalid mapping device")
        status = record["calibration_status"]
        if status not in {
            "profile_applied",
            "legacy_unverified",
            "profile_bypassed_gain",
            "profile_bypassed_range",
            "mixed_unverified",
        }:
            raise SoundscapeError("Invalid calibration status")
        session = record["session"]
        if not isinstance(session, str) or not re.fullmatch("[a-f0-9]{32}", session):
            raise SoundscapeError("Invalid mapping session")
        sequence = record["sequence"]
        if isinstance(sequence, bool) or not isinstance(sequence, int) or sequence < 0:
            raise SoundscapeError("Invalid mapping sequence")
        return {
            "session": session,
            "device": device,
            "sequence": sequence,
            "end_unix": float(end),
            "duration_sec": float(duration),
            "cell_row": row,
            "cell_column": column,
            "levels_db": levels,
            "bands_db": bands,
            "calibration_status": status,
        }
    except SoundscapeError:
        raise
    except (KeyError, TypeError, ValueError, OverflowError, AttributeError):
        raise SoundscapeError("Invalid mapping record") from None


def read_records(path):
    """Read bounded, validated records; corrupt lines are counted, never printed."""
    records, rejected, seen = [], 0, set()
    with Path(path).open(encoding="utf-8") as stream:
        for line in stream:
            try:
                if len(line) > 16384:
                    raise SoundscapeError("Mapping record too large")
                record = validate_record(json.loads(line))
            except (ValueError, TypeError):
                rejected += 1
                continue
            key = (record["session"], record["device"], record["sequence"])
            if key not in seen:
                seen.add(key)
                records.append(record)
            if len(records) > 100000:
                raise SoundscapeError("Map input exceeds 100000 intervals; split the survey files")
    return records, rejected


def aggregate_cells(records):
    """Duration-weighted energy averages, grouped only at actually measured cells."""
    cells = {}
    for record in records:
        key = (record["cell_row"], record["cell_column"])
        cell = cells.setdefault(
            key,
            {
                "row": key[0],
                "column": key[1],
                "duration_sec": 0.0,
                "intervals": 0,
                "energies": [0.0] * 3,
                "band_energies": [0.0] * len(FREQUENCY_KEYS),
            },
        )
        duration = record["duration_sec"]
        cell["duration_sec"] += duration
        cell["intervals"] += 1
        for i, channel in enumerate(("A", "C", "Z")):
            cell["energies"][i] += duration * 10 ** (record["levels_db"][channel] / 10)
        for i, level in enumerate(record["bands_db"]):
            cell["band_energies"][i] += duration * 10 ** (level / 10)
    for cell in cells.values():
        cell["levels_db"] = {
            channel: 10 * math.log10(cell["energies"][i] / cell["duration_sec"])
            for i, channel in enumerate(("A", "C", "Z"))
        }
        cell["bands_db"] = [
            10 * math.log10(value / cell["duration_sec"]) for value in cell["band_energies"]
        ]
        del cell["energies"], cell["band_energies"]
    return list(cells.values())
