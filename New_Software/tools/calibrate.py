"""Fit a device profile from real reference-meter CSV pairs and independent validation."""

import argparse
import csv
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from config.telemetry import FREQUENCY_KEYS  # noqa: E402
from core.calibration import CalibrationError, acoustic_fingerprint, fit_profile, validate_profile  # noqa: E402


def read_pairs(path):
    """Read only recognized numeric fields; never copy locations, labels or credentials."""
    allowed = {
        "hardware_gain",
        "device_lzeq",
        "reference_lzeq",
        "device_laeq",
        "reference_laeq",
        "device_lceq",
        "reference_lceq",
    }
    allowed.update(prefix + key for prefix in ("device_", "reference_") for key in FREQUENCY_KEYS)
    rows = []
    try:
        with Path(path).open(encoding="utf-8-sig", newline="") as stream:
            for row_number, row in enumerate(csv.DictReader(stream), 2):
                try:
                    rows.append(
                        {
                            key: float(value)
                            for key, value in row.items()
                            if key in allowed and value not in (None, "")
                        }
                    )
                except (ValueError, TypeError):
                    raise CalibrationError(
                        f"Invalid numeric calibration input on row {row_number}"
                    ) from None
    except OSError:
        raise CalibrationError("Calibration CSV could not be read") from None
    return rows


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--training", required=True, help="Paired device/reference CSV")
    parser.add_argument(
        "--validation", required=True, help="Different, independent measurement CSV"
    )
    parser.add_argument("--mode", choices=["broadband", "bands"], default="broadband")
    parser.add_argument("--output", required=True, help="New JSON profile file")
    args = parser.parse_args(argv)
    try:
        training, validation = read_pairs(args.training), read_pairs(args.validation)
        if (
            Path(args.training).resolve() == Path(args.validation).resolve()
            or training == validation
        ):
            raise CalibrationError("Training and validation must be different measurement sets")
        if any("device_lceq" in row or "reference_lceq" in row for row in training) != any(
            "device_lceq" in row or "reference_lceq" in row for row in validation
        ):
            raise CalibrationError(
                "Include paired C measurements in both training and validation, or neither"
            )
        # Import the actual configuration instead of duplicating microphone constants.
        import main as application

        fingerprint = acoustic_fingerprint(
            application.SAMPLE_RATE,
            application.MIC_REF_AMPL,
            application.MIC_OFFSET_DB,
            application.A_WEIGHTING_CORRECTIONS,
            application.C_WEIGHTING_CORRECTIONS,
        )
        profile = fit_profile(training, mode=args.mode, fingerprint=fingerprint)
        report = validate_profile(
            profile,
            validation,
            application.A_WEIGHTING_CORRECTIONS,
            application.C_WEIGHTING_CORRECTIONS,
        )
        output = profile.as_dict()
        output["validation"] = report
        destination = Path(args.output)
        destination.parent.mkdir(parents=True, exist_ok=True)
        # Never overwrite a working calibration profile during an unsuccessful fit.
        with destination.open("x", encoding="utf-8") as stream:
            json.dump(output, stream, indent=2, allow_nan=False)
            stream.write("\n")
        print(
            "Validation passed."
            if report["passed"]
            else "Validation failed; candidate cannot be activated."
        )
        for channel, stats in report["channels"].items():
            print(
                f"{channel}: MAE {stats['mae_db']:.2f} dB; maximum error {stats['max_abs_error_db']:.2f} dB"
            )
        print("Results apply only to the tested gain, spectrum and level range; not certification.")
        return 0 if report["passed"] else 2
    except (CalibrationError, OSError) as error:
        print(
            str(error)
            if isinstance(error, CalibrationError)
            else "Profile output could not be written.",
            file=sys.stderr,
        )
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
