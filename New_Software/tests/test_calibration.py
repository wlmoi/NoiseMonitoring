"""Measured-calibration regression checks; generated measurements stay in tests only."""

from contextlib import redirect_stderr, redirect_stdout
import csv
import io
import json
from queue import Queue
import unittest
import uuid
from unittest.mock import MagicMock, patch

from _support import Counter, InputQueue, ROOT, StopEvent, main, np
from config.telemetry import FREQUENCY_KEYS
from core.calibration import (
    CalibrationError,
    CalibrationProfile,
    acoustic_fingerprint,
    fit_profile,
    load_profile,
    total_level,
    validate_profile,
)
from tools import calibrate


def pairs(levels=(60, 70, 80), z_bias=1.2, a_bias=3.55):
    return [
        {
            "hardware_gain": 1.25,
            "device_lzeq": level + z_bias,
            "reference_lzeq": level,
            "device_laeq": level - 3 + a_bias,
            "reference_laeq": level - 3,
        }
        for level in levels
    ]


def fingerprint():
    return acoustic_fingerprint(
        main.SAMPLE_RATE,
        main.MIC_REF_AMPL,
        main.MIC_OFFSET_DB,
        main.A_WEIGHTING_CORRECTIONS,
        main.C_WEIGHTING_CORRECTIONS,
    )


class CalibrationTests(unittest.TestCase):
    def setUp(self):
        (ROOT / ".cache").mkdir(exist_ok=True)
        # Normal directory permissions also work in Windows restricted-token test runs.
        self.folder = ROOT / ".cache" / ("calibration-test-" + uuid.uuid4().hex)
        self.folder.mkdir()
        self.addCleanup(self.clean_folder)

    def clean_folder(self):
        for item in self.folder.iterdir():
            item.unlink()
        self.folder.rmdir()

    def profile_document(self):
        profile = fit_profile(pairs(), mode="broadband", fingerprint=fingerprint())
        document = profile.as_dict()
        document["validation"] = validate_profile(
            profile, pairs((65, 75, 85)), main.A_WEIGHTING_CORRECTIONS, main.C_WEIGHTING_CORRECTIONS
        )
        return document

    def write_profile(self, document):
        target = self.folder / "profile.json"
        target.write_text(json.dumps(document), encoding="utf-8")
        return target

    def test_report_pairs_show_distinct_a_z_bias_not_one_gain_fix(self):
        # B500 tables: retrospective fitting only, not independent bench validation.
        rows = [
            dict(
                hardware_gain=1.25,
                device_lzeq=z,
                reference_lzeq=rz,
                device_laeq=a,
                reference_laeq=ra,
            )
            for z, rz, a, ra in [
                (103.6, 102.4, 102.7, 99.15),
                (108.7, 107.3, 107.7, 103.93),
                (113.2, 112.1, 112.1, 108.75),
            ]
        ]
        profile = fit_profile(rows, mode="broadband", fingerprint="test")
        self.assertAlmostEqual(profile.band_offsets_db[0], -1.2)
        self.assertAlmostEqual(profile.a_residual_db, -2.35)
        self.assertNotIn("validation", profile.as_dict())

    def test_fit_rejects_missing_nonfinite_extreme_and_inconsistent_measurements(self):
        cases = [pairs()[:2]]
        for key, value in [
            ("device_laeq", float("nan")),
            ("device_lzeq", 1e300),
            ("hardware_gain", 2.0),
        ]:
            rows = pairs()
            rows[1][key] = value
            cases.append(rows)
        rows = pairs()
        rows[0]["device_lceq"] = 50
        cases.append(rows)
        for rows in cases:
            with self.subTest(rows=len(rows)), self.assertRaises(CalibrationError):
                fit_profile(rows, mode="broadband", fingerprint="test")

    def test_gain_binding_and_energy_sum(self):
        profile = fit_profile(pairs(), mode="broadband", fingerprint="test")
        self.assertTrue(profile.matches_gain([1.25] * 8))
        self.assertFalse(profile.matches_gain([1.25, 1.3125]))
        self.assertFalse(profile.matches_gain([]))
        self.assertAlmostEqual(total_level([50.0] * 31), 50 + 10 * np.log10(31))
        self.assertAlmostEqual(total_level([10000.0] * 31), 10000 + 10 * np.log10(31))

    def test_band_fit_validates_independent_spectra_using_existing_weighting(self):
        def spectra(levels):
            rows = []
            for level in levels:
                bands = np.arange(31.0) / 10 + level
                reference = bands - np.linspace(1, 4, 31)
                row = dict(
                    hardware_gain=1.25,
                    device_lzeq=total_level(bands),
                    reference_lzeq=total_level(reference),
                    device_laeq=total_level(bands, main.A_WEIGHTING_CORRECTIONS),
                    reference_laeq=total_level(reference, main.A_WEIGHTING_CORRECTIONS),
                )
                row.update({"device_" + key: value for key, value in zip(FREQUENCY_KEYS, bands)})
                row.update(
                    {"reference_" + key: value for key, value in zip(FREQUENCY_KEYS, reference)}
                )
                rows.append(row)
            return rows

        profile = fit_profile(spectra((40, 50, 60)), mode="bands", fingerprint="test")
        report = validate_profile(
            profile,
            spectra((45, 55, 65)),
            main.A_WEIGHTING_CORRECTIONS,
            main.C_WEIGHTING_CORRECTIONS,
        )
        self.assertTrue(report["passed"])
        self.assertLess(report["channels"]["A"]["max_abs_error_db"], 1e-10)
        holdout = spectra((45, 55, 65))
        # A low-band failure can be hidden in totals; require each band to pass too.
        holdout[0]["reference_" + FREQUENCY_KEYS[0]] += 10
        failed = validate_profile(
            profile, holdout, main.A_WEIGHTING_CORRECTIONS, main.C_WEIGHTING_CORRECTIONS
        )
        self.assertFalse(failed["passed"])
        self.assertGreater(failed["bands"][0]["max_abs_error_db"], 3)
        with self.assertRaises(CalibrationError):
            fit_profile(pairs(), mode="bands", fingerprint="test")

    def test_independent_failure_is_not_activated(self):
        profile = fit_profile(pairs(), mode="broadband", fingerprint=fingerprint())
        report = validate_profile(
            profile,
            pairs((65, 75, 85), a_bias=10),
            main.A_WEIGHTING_CORRECTIONS,
            main.C_WEIGHTING_CORRECTIONS,
        )
        self.assertFalse(report["passed"])
        document = profile.as_dict()
        document["validation"] = report
        with self.assertRaises(CalibrationError):
            load_profile(self.write_profile(document), fingerprint())

    def test_loader_checks_stats_fingerprint_and_operating_range(self):
        document = self.profile_document()
        profile = load_profile(self.write_profile(document), fingerprint())
        self.assertTrue(profile.covers_levels(75, 72))
        self.assertFalse(profile.covers_levels(20, 17))
        with self.assertRaises(CalibrationError):
            load_profile(self.write_profile(document), "different")
        for mutation in ("stats", "range", "correction", "unvalidated"):
            document = self.profile_document()
            if mutation == "stats":
                document["validation"]["channels"]["A"]["max_abs_error_db"] = float("nan")
            elif mutation == "range":
                document["validation"]["reference_a_range_db"] = [100, 20]
            elif mutation == "correction":
                document["band_offsets_db"][0] = float("inf")
            else:
                document.pop("validation")
            with self.subTest(mutation=mutation), self.assertRaises(CalibrationError):
                load_profile(self.write_profile(document), fingerprint())

    def test_partial_c_validation_cannot_be_silently_ignored(self):
        profile = fit_profile(pairs(), mode="broadband", fingerprint="test")
        rows = pairs((65, 75, 85))
        rows[0]["reference_lceq"] = 65
        with self.assertRaises(CalibrationError):
            validate_profile(
                profile, rows, main.A_WEIGHTING_CORRECTIONS, main.C_WEIGHTING_CORRECTIONS
            )

    def test_fitted_c_correction_requires_and_passes_independent_c_validation(self):
        training, validation = pairs(), pairs((65, 75, 85))
        for row in training + validation:
            row.update(device_lceq=row["reference_lzeq"] + 4, reference_lceq=row["reference_lzeq"])
        profile = fit_profile(training, mode="broadband", fingerprint=fingerprint())
        with self.assertRaises(CalibrationError):
            validate_profile(
                profile,
                pairs((65, 75, 85)),
                main.A_WEIGHTING_CORRECTIONS,
                main.C_WEIGHTING_CORRECTIONS,
            )
        report = validate_profile(
            profile, validation, main.A_WEIGHTING_CORRECTIONS, main.C_WEIGHTING_CORRECTIONS
        )
        self.assertTrue(report["passed"])
        self.assertLess(report["channels"]["C"]["max_abs_error_db"], 1e-10)

    def csv(self, name, rows):
        target = self.folder / name
        with target.open("w", newline="", encoding="utf-8") as stream:
            writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
            writer.writeheader()
            writer.writerows(rows)
        return target

    def test_cli_real_pair_workflow_refuses_overwrite_and_reused_data(self):
        training = self.csv("training.csv", pairs())
        validation = self.csv("validation.csv", pairs((65, 75, 85)))
        target = self.folder / "validated.json"
        arguments = [
            "--training",
            str(training),
            "--validation",
            str(validation),
            "--output",
            str(target),
        ]
        with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
            self.assertEqual(calibrate.main(arguments), 0)
            before = target.read_bytes()
            self.assertEqual(calibrate.main(arguments), 2)
            self.assertEqual(target.read_bytes(), before)
            arguments[3] = str(training)
            arguments[-1] = str(self.folder / "reused.json")
            self.assertEqual(calibrate.main(arguments), 2)
        load_profile(target, fingerprint())
        self.assertFalse((self.folder / "reused.json").exists())

    def test_csv_ignores_sensitive_extra_fields_and_reports_errors_without_values(self):
        rows = pairs()
        for row in rows:
            row["latitude"] = "sensitive-location"
            row["token"] = "sensitive-token"
        target = self.csv("pairs.csv", rows)
        self.assertEqual(calibrate.read_pairs(target), pairs())
        rows[0]["device_lzeq"] = "sensitive-input"
        with self.assertRaises(CalibrationError) as error:
            calibrate.read_pairs(self.csv("broken.csv", rows))
        self.assertNotIn("sensitive", str(error.exception))


class AnalyzerCalibrationTests(unittest.TestCase):
    def analyze(self, *, profile, gains=None, modes=None, mapping=False, clipped=False):
        stop, output = StopEvent(), Queue()
        n = 60 * main.PACKETS_PER_SECOND
        gains = gains or [1.25] * n
        modes = modes or [0] * n
        packets = [
            dict(
                raw_samples=np.full(
                    main.SAMPLES_SHORT, (1 << 23) if clipped else 1, dtype=np.float32
                ),
                calib=gain,
                batt=75,
                calib_mode=mode,
            )
            for gain, mode in zip(gains, modes)
        ]
        bank = MagicMock()
        bank.freq = list(range(31))
        bank.filter_signal_to_leq_bands.side_effect = lambda _: np.full(31, 50.0)
        with (
            patch.object(main, "OctaveFilterBank", return_value=bank),
            patch.object(main, "calibration_path", return_value="selected" if profile else None),
            patch.object(main, "load_profile", return_value=profile),
            patch.object(main, "soundscape_path", return_value="enabled" if mapping else None),
            self.assertLogs(level="INFO"),
        ):
            main.octave_leq_analyzer_process(
                InputQueue(packets, stop), output, "A", "C", "second", Counter(), stop
            )
        return list(output.queue)

    def profile(self):
        return CalibrationProfile("broadband", 1.25, (-1.2,) * 31, -2.35, 0, "test")

    def test_opt_in_correction_and_internal_metadata_without_changing_default(self):
        legacy = self.analyze(profile=None)[0]
        corrected = self.analyze(profile=self.profile())[0]
        self.assertNotIn("_calibration_status", legacy)
        self.assertEqual(corrected["_calibration_status"], "profile_applied")
        self.assertAlmostEqual(corrected["leq_total_raw"], legacy["leq_total_raw"] - 1.2)
        self.assertAlmostEqual(
            corrected["leq_total_weighted_a"], legacy["leq_total_weighted_a"] - 3.55
        )
        self.assertEqual(corrected["gain"], legacy["gain"])

    def test_gain_mode_and_range_bypass(self):
        for gains, modes, expected in [
            ([2.0] * 480, [0] * 480, "profile_bypassed_gain"),
            ([1.25, 2.0] * 240, [0] * 480, "profile_bypassed_gain"),
            ([1.25] * 8, [1] * 8, "calibration_mode"),
            ([1.25] * 480, [1, 0, 0, 0, 0, 0, 0, 0] * 60, "calibration_mode"),
        ]:
            with self.subTest(expected=expected):
                result = self.analyze(profile=self.profile(), gains=gains, modes=modes)[0]
                self.assertEqual(result["_calibration_status"], expected)
                self.assertEqual(result["leq_bands_raw"], [50.0] * 31)
        narrow = CalibrationProfile(
            "broadband", 1.25, (-1.2,) * 31, -2.35, 0, "test", (90, 100), (90, 100), 3
        )
        result = self.analyze(profile=narrow)[0]
        self.assertEqual(result["_calibration_status"], "profile_bypassed_range")
        mapped = self.analyze(profile=None, mapping=True, modes=[1, 0, 0, 0, 0, 0, 0, 0] * 60)[0]
        self.assertEqual(mapped["_calibration_status"], "calibration_mode")

    def test_mixed_gain_minute_label_and_clipping_metadata(self):
        gains = [1.25] * 240 + [2.0] * 240
        result = self.analyze(profile=self.profile(), gains=gains, mapping=True, clipped=True)[0]
        self.assertEqual(result["_calibration_status"], "mixed_unverified")
        self.assertTrue(result["_potentially_clipped"])
        self.assertEqual(result["_measurement_duration_sec"], 60)


if __name__ == "__main__":
    unittest.main()
