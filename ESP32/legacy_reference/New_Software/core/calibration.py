"""Measured, opt-in corrections without modifying firmware gain or frequency weighting."""

from dataclasses import dataclass
import hashlib
import json
import math
from pathlib import Path
import statistics
from typing import Optional

import numpy as np

from config.telemetry import FREQUENCY_KEYS


class CalibrationError(ValueError):
    """Invalid or incompatible calibration input; messages never contain input values."""


def acoustic_fingerprint(sample_rate, mic_ref_ampl, offset_db, weighting_a, weighting_c):
    """Bind a profile to the existing acoustic scale/weighting configuration."""
    data = [
        sample_rate,
        mic_ref_ampl,
        offset_db,
        list(weighting_a),
        list(weighting_c),
        FREQUENCY_KEYS,
        "legacy-third-octave-v1",
    ]
    return hashlib.sha256(json.dumps(data, allow_nan=False).encode()).hexdigest()


def _number(value):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
        raise CalibrationError("Calibration requires finite numeric values")
    return float(value)


def _level(value):
    value = _number(value)
    if abs(value) > 200:
        raise CalibrationError("Calibration levels exceed the supported numeric range")
    return value


def _has_c_pairs(rows):
    fields = [("device_lceq" in row, "reference_lceq" in row) for row in rows]
    if any(a != b for a, b in fields) or (
        any(a for a, _ in fields) and not all(a for a, _ in fields)
    ):
        raise CalibrationError("C-weighted references must be paired for every interval or omitted")
    if all(a for a, _ in fields):
        for row in rows:
            _level(row["device_lceq"])
            _level(row["reference_lceq"])
        return True
    return False


def total_level(bands, weighting=None):
    """Stable energy sum used by calibration validation; no arithmetic dB averaging."""
    values = np.asarray(bands, dtype=float)
    if weighting is not None:
        values = values + np.asarray(weighting, dtype=float)
    if values.shape != (len(FREQUENCY_KEYS),) or not np.isfinite(values).all():
        raise CalibrationError("Invalid calibration spectrum")
    peak = float(np.max(values))
    return peak + 10 * math.log10(float(np.sum(10 ** ((values - peak) / 10))))


@dataclass(frozen=True)
class CalibrationProfile:
    """Immutable corrections measured for one device/gain/configuration."""

    mode: str
    hardware_gain: float
    band_offsets_db: tuple
    a_residual_db: float
    c_residual_db: float
    fingerprint: str
    validated_a_range: Optional[tuple] = None
    validated_z_range: Optional[tuple] = None
    validation_tolerance: float = 0.0

    def matches_gain(self, gains):
        return bool(gains) and all(
            math.isclose(value, self.hardware_gain, rel_tol=1e-6, abs_tol=1e-8) for value in gains
        )

    def correct(self, bands, weighting_a, weighting_c):
        corrected = np.asarray(bands, dtype=float) + self.band_offsets_db
        return (
            corrected,
            total_level(corrected),
            total_level(corrected, weighting_a) + self.a_residual_db,
            total_level(corrected, weighting_c) + self.c_residual_db,
        )

    def covers_levels(self, z, a):
        """Avoid extrapolating a loaded profile beyond its measured level range."""
        return all(
            bounds is None
            or bounds[0] - self.validation_tolerance
            <= value
            <= bounds[1] + self.validation_tolerance
            for value, bounds in ((z, self.validated_z_range), (a, self.validated_a_range))
        )

    def as_dict(self):
        return {
            "schema_version": 1,
            "mode": self.mode,
            "hardware_gain": self.hardware_gain,
            "band_offsets_db": list(self.band_offsets_db),
            "a_residual_db": self.a_residual_db,
            "c_residual_db": self.c_residual_db,
            "fingerprint": self.fingerprint,
            "frequency_keys": list(FREQUENCY_KEYS),
        }


def _check_measurements(rows, hardware_gain):
    if len(rows) < 3:
        raise CalibrationError("At least three independent measurement intervals are required")
    for row in rows:
        for key in (
            "device_lzeq",
            "reference_lzeq",
            "device_laeq",
            "reference_laeq",
            "hardware_gain",
        ):
            if key not in row:
                raise CalibrationError("Missing required calibration measurement field")
            _number(row[key]) if key == "hardware_gain" else _level(row[key])
        if not math.isclose(row["hardware_gain"], hardware_gain, rel_tol=1e-6, abs_tol=1e-8):
            raise CalibrationError("All measurements must use the same positive hardware gain")


def fit_profile(rows, *, mode, fingerprint):
    """Fit corrections from measured pairs; fitting alone never marks a profile validated."""
    if not rows:
        raise CalibrationError("No calibration measurements supplied")
    gain = _number(rows[0].get("hardware_gain"))
    if gain <= 0:
        raise CalibrationError("Calibration hardware gain must be positive")
    _check_measurements(rows, gain)
    include_c = _has_c_pairs(rows)
    if mode == "broadband":
        offset = statistics.median(row["reference_lzeq"] - row["device_lzeq"] for row in rows)
        offsets = (offset,) * len(FREQUENCY_KEYS)
        a_residual = statistics.median(
            row["reference_laeq"] - row["device_laeq"] - offset for row in rows
        )
        c_residual = (
            statistics.median(
                _level(row["reference_lceq"]) - _level(row["device_lceq"]) - offset for row in rows
            )
            if include_c
            else 0.0
        )
    elif mode == "bands":
        offsets = []
        for key in FREQUENCY_KEYS:
            if any("device_" + key not in row or "reference_" + key not in row for row in rows):
                raise CalibrationError(
                    "Band calibration requires paired measurements for all 31 bands"
                )
            offsets.append(
                statistics.median(
                    _level(row["reference_" + key]) - _level(row["device_" + key]) for row in rows
                )
            )
        offsets, a_residual, c_residual = tuple(offsets), 0.0, 0.0
    else:
        raise CalibrationError("Unknown calibration mode")
    return CalibrationProfile(mode, gain, offsets, a_residual, c_residual, fingerprint)


def validate_profile(profile, rows, weighting_a, weighting_c, tolerance_db=3.0):
    """Validate on a separate set; passing applies only to that tested operating range."""
    _check_measurements(rows, profile.hardware_gain)
    tolerance_db = _number(tolerance_db)
    if not 0 < tolerance_db <= 3:
        raise CalibrationError("Validation tolerance must be positive and no greater than 3 dB")
    errors = {"A": [], "Z": []}
    band_errors = [[] for _ in FREQUENCY_KEYS]
    include_c = _has_c_pairs(rows)
    if profile.c_residual_db != 0 and not include_c:
        raise CalibrationError("A fitted C correction requires independent C reference validation")
    if include_c:
        errors["C"] = []
    for row in rows:
        if profile.mode == "bands":
            try:
                bands = [_level(row["device_" + key]) for key in FREQUENCY_KEYS]
                reference_bands = [_level(row["reference_" + key]) for key in FREQUENCY_KEYS]
            except KeyError:
                raise CalibrationError(
                    "Validation spectra must contain all 31 device/reference bands"
                ) from None
            corrected, z, a, c = profile.correct(bands, weighting_a, weighting_c)
            for errors_in_band, device, reference in zip(band_errors, corrected, reference_bands):
                errors_in_band.append(float(device) - reference)
        else:
            z = row["device_lzeq"] + profile.band_offsets_db[0]
            a = row["device_laeq"] + profile.band_offsets_db[0] + profile.a_residual_db
            c = (
                _level(row["device_lceq"]) + profile.band_offsets_db[0] + profile.c_residual_db
                if include_c
                else None
            )
        errors["Z"].append(z - row["reference_lzeq"])
        errors["A"].append(a - row["reference_laeq"])
        if include_c:
            errors["C"].append(c - _level(row["reference_lceq"]))
    channels = {
        key: {
            "bias_db": statistics.mean(values),
            "mae_db": statistics.mean(abs(value) for value in values),
            "max_abs_error_db": max(abs(value) for value in values),
        }
        for key, values in errors.items()
    }
    report = {
        "passed": all(stats["max_abs_error_db"] <= tolerance_db for stats in channels.values()),
        "intervals": len(rows),
        "tolerance_db": tolerance_db,
        "channels": channels,
        "reference_a_range_db": [
            min(row["reference_laeq"] for row in rows),
            max(row["reference_laeq"] for row in rows),
        ],
        "reference_z_range_db": [
            min(row["reference_lzeq"] for row in rows),
            max(row["reference_lzeq"] for row in rows),
        ],
        "scope": "Measured validation intervals only; not certification",
    }
    if profile.mode == "bands":
        report["bands"] = [
            {
                "bias_db": statistics.mean(values),
                "mae_db": statistics.mean(abs(value) for value in values),
                "max_abs_error_db": max(abs(value) for value in values),
            }
            for values in band_errors
        ]
        report["passed"] &= all(
            stats["max_abs_error_db"] <= tolerance_db for stats in report["bands"]
        )
    return report


def load_profile(path, fingerprint):
    """Refuse corrupt, unvalidated or acoustically incompatible profiles explicitly."""
    try:
        document = json.loads(Path(path).read_text(encoding="utf-8"))
        if document.get("schema_version") != 1 or document.get("frequency_keys") != list(
            FREQUENCY_KEYS
        ):
            raise CalibrationError("Unsupported calibration profile schema or frequency order")
        if document.get("fingerprint") != fingerprint:
            raise CalibrationError("Calibration profile does not match acoustic configuration")
        validation = document.get("validation", {})
        intervals = validation.get("intervals", 0)
        if (
            validation.get("passed") is not True
            or isinstance(intervals, bool)
            or not isinstance(intervals, int)
            or intervals < 3
        ):
            raise CalibrationError("Calibration profile has not passed independent validation")
        tolerance = _number(validation["tolerance_db"])
        if not 0 < tolerance <= 3:
            raise CalibrationError("Invalid calibration validation tolerance")
        for channel in ("A", "Z", *(["C"] if "C" in validation["channels"] else [])):
            stats = validation["channels"][channel]
            bias, mae, maximum = (
                _number(stats[key]) for key in ("bias_db", "mae_db", "max_abs_error_db")
            )
            if not 0 <= abs(bias) <= mae + 1e-9 or not 0 <= mae <= maximum <= tolerance:
                raise CalibrationError("Calibration validation statistics are inconsistent")
        ranges = []
        for channel in ("a", "z"):
            bounds = tuple(_level(v) for v in validation[f"reference_{channel}_range_db"])
            if len(bounds) != 2 or bounds[0] > bounds[1]:
                raise CalibrationError("Invalid calibration validation range")
            ranges.append(bounds)
        if document.get("mode") not in ("broadband", "bands"):
            raise CalibrationError("Unknown calibration profile mode")
        if document["mode"] == "bands":
            band_stats = validation["bands"]
            if len(band_stats) != len(FREQUENCY_KEYS):
                raise CalibrationError(
                    "Band profile requires independent validation of all 31 bands"
                )
            for stats in band_stats:
                bias, mae, maximum = (
                    _number(stats[key]) for key in ("bias_db", "mae_db", "max_abs_error_db")
                )
                if not 0 <= abs(bias) <= mae + 1e-9 or not 0 <= mae <= maximum <= tolerance:
                    raise CalibrationError("Invalid calibration band validation")
        offsets = tuple(_level(value) for value in document["band_offsets_db"])
        gain = _number(document["hardware_gain"])
        if len(offsets) != len(FREQUENCY_KEYS) or gain <= 0:
            raise CalibrationError("Invalid calibration gain or correction count")
        if document["mode"] == "broadband" and any(value != offsets[0] for value in offsets):
            raise CalibrationError("Broadband calibration requires a uniform band offset")
        if _level(document["c_residual_db"]) != 0 and "C" not in validation["channels"]:
            raise CalibrationError(
                "A fitted C correction requires independent C reference validation"
            )
        return CalibrationProfile(
            document["mode"],
            gain,
            offsets,
            _level(document["a_residual_db"]),
            _level(document["c_residual_db"]),
            fingerprint,
            ranges[0],
            ranges[1],
            tolerance,
        )
    except CalibrationError:
        raise
    except (OSError, ValueError, KeyError, TypeError, AttributeError, OverflowError):
        raise CalibrationError("Calibration profile could not be read or validated") from None
