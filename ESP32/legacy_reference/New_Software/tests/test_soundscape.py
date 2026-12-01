"""Mapping uses test-only fixes here; production never manufactures location samples."""

from contextlib import nullcontext
import json
import math
from types import SimpleNamespace
import unittest
import uuid
from unittest.mock import MagicMock, patch

from _support import InputQueue, ROOT, StopEvent, main, result_packet
from config.telemetry import FREQUENCY_KEYS
from services.publisher import run_publisher
from services.soundscape import (
    SoundscapeError,
    SoundscapeRecorder,
    aggregate_cells,
    cell_center,
    coarse_cell,
    read_records,
    validate_record,
)
from services.telemetry import build_payload
from tools.soundscape import build_map


class MappingTests(unittest.TestCase):
    def setUp(self):
        (ROOT / ".cache").mkdir(exist_ok=True)
        self.folder = ROOT / ".cache" / ("mapping-test-" + uuid.uuid4().hex)
        self.folder.mkdir()
        self.addCleanup(self.clean_folder)
        self.path = self.folder / "survey.jsonl"
        self.fix = [12.345678, 45.678912, True, 998.0]
        self.recorder = SoundscapeRecorder(self.path, lambda: self.fix, clock=lambda: 1000.0)
        self.result = result_packet(mode="minute")
        self.result.update(
            calib_mode=0,
            _measurement_end_unix=999.0,
            _measurement_duration_sec=60,
            _calibration_status="profile_applied",
        )
        self.payload = build_payload(self.result, *self.fix[:3])

    def clean_folder(self):
        for item in self.folder.iterdir():
            item.unlink()
        self.folder.rmdir()

    def record(self):
        self.assertTrue(self.recorder(self.result, self.payload))
        return json.loads(self.path.read_text(encoding="utf-8"))

    def test_only_coarse_locations_persist_and_duplicates_are_skipped(self):
        record = self.record()
        text = self.path.read_text(encoding="utf-8")
        for value in ("12.345678", "45.678912", '"lat"', '"lon"', "raw_samples"):
            self.assertNotIn(value, text)
        self.assertEqual((record["cell_row"], record["cell_column"]), coarse_cell(*self.fix[:2]))
        self.assertEqual(cell_center(record["cell_row"], record["cell_column"]), (12.345, 45.679))
        self.assertFalse(self.recorder(self.result, self.payload))
        self.assertEqual(len(self.path.read_text().splitlines()), 1)

    def test_invalid_stale_future_and_delayed_fixes_do_not_create_records(self):
        for valid, fix_time, end in [
            (False, 998, 999),
            (True, 900, 999),
            (True, 1001, 999),
            (True, 998, 900),
            (True, 998, float("nan")),
        ]:
            with self.subTest(valid=valid, fix_time=fix_time):
                self.fix[2:] = [valid, fix_time]
                self.result["_measurement_end_unix"] = end
                self.assertFalse(self.recorder(self.result, self.payload))
        self.assertFalse(self.path.exists())

    def test_calibration_mode_clipping_and_mixed_mode_are_excluded(self):
        self.payload["calib_mode"] = 1
        self.assertFalse(self.recorder(self.result, self.payload))
        self.payload["calib_mode"] = 0
        self.result["_potentially_clipped"] = True
        self.assertFalse(self.recorder(self.result, self.payload))
        self.result["_potentially_clipped"] = False
        self.result["_calibration_status"] = "calibration_mode"
        self.assertFalse(self.recorder(self.result, self.payload))

    def test_invalid_measurements_and_extreme_levels_are_rejected(self):
        for value in (float("inf"), float("nan"), 1e300):
            self.payload[FREQUENCY_KEYS[0]] = value
            with self.assertRaises(SoundscapeError):
                self.recorder(self.result, self.payload)
        self.assertFalse(self.path.exists())

    def test_cell_boundaries_and_invalid_fix(self):
        self.assertEqual(coarse_cell(90, 180), (44999, 89999))
        self.assertEqual(coarse_cell(-90, -180), (-45000, -90000))
        for fix in [(91, 0), (0, 181), (float("nan"), 0)]:
            with self.assertRaises(SoundscapeError):
                coarse_cell(*fix)

    def test_reader_counts_invalid_lines_deduplicates_and_whitelists(self):
        record = self.record()
        record.update(latitude=self.fix[0], longitude=self.fix[1], token="test-only-sensitive")
        with self.path.open("a", encoding="utf-8") as stream:
            stream.write(json.dumps(record) + "\nnot-json\n")
        records, rejected = read_records(self.path)
        self.assertEqual((len(records), rejected), (1, 1))
        self.assertNotIn("latitude", records[0])
        self.assertNotIn("token", records[0])
        for mutation in (
            {"cell_row": True},
            {"duration_sec": float("nan")},
            {"sequence": True},
            {"session": "<script>"},
        ):
            with self.subTest(mutation=mutation), self.assertRaises(SoundscapeError):
                validate_record({**record, **mutation})

    def test_duration_weighted_energy_average_not_arithmetic_db_average(self):
        first = validate_record(self.record())
        first.update(duration_sec=10, levels_db=dict(A=40, C=40, Z=40), bands_db=[40] * 31)
        second = {
            **first,
            "duration_sec": 30,
            "levels_db": dict(A=60, C=60, Z=60),
            "bands_db": [60] * 31,
        }
        cells = aggregate_cells([first, second])
        expected = 10 * math.log10((10 * 10**4 + 30 * 10**6) / 40)
        self.assertAlmostEqual(cells[0]["levels_db"]["A"], expected)
        self.assertAlmostEqual(cells[0]["bands_db"][0], expected)
        self.assertEqual(cells[0]["intervals"], 2)

    def test_offline_builder_removes_exact_coordinates_and_never_overwrites(self):
        record = self.record()
        record.update(latitude=self.fix[0], longitude=self.fix[1], token="test-only-sensitive")
        self.path.write_text(json.dumps(record), encoding="utf-8")
        target = self.folder / "survey.html"
        self.assertEqual(build_map(self.path, target), (1, 0))
        html = target.read_text(encoding="utf-8")
        for value in (str(self.fix[0]), str(self.fix[1]), "test-only-sensitive"):
            self.assertNotIn(value, html)
        self.assertIn('id="initial-records"', html)
        self.assertNotIn('src="soundscape.js"', html)
        self.assertNotIn('href="soundscape.css"', html)
        with self.assertRaises(FileExistsError):
            build_map(self.path, target)

    def test_mapping_failure_preserves_mqtt_and_does_not_log_private_error_text(self):
        stop, client = StopEvent(), MagicMock()
        client.publish.return_value.rc = 0
        mqtt = SimpleNamespace(Client=MagicMock(return_value=client), MQTT_ERR_SUCCESS=0)
        recorder = MagicMock(side_effect=OSError("test-only-sensitive"))
        with self.assertLogs("publisher", level="INFO") as logs:
            run_publisher(
                InputQueue([self.result], stop),
                None,
                None,
                [],
                stop,
                mqtt=mqtt,
                host="localhost",
                port=1883,
                topic=main.MQTT_TOPIC,
                get_gps=lambda *_: tuple(self.fix[:3]),
                plot_result=MagicMock(),
                record_result=recorder,
            )
        self.assertNotIn("test-only-sensitive", "\n".join(logs.output))
        self.assertNotIn(str(self.fix[0]), "\n".join(logs.output))
        self.assertEqual(json.loads(client.publish.call_args.args[1]), self.payload)
        client.disconnect.assert_called_once()

    def test_shared_fix_snapshot_uses_existing_lock_without_new_requests(self):
        gps = [12.5, 45.5, 1.0]
        stamp = SimpleNamespace(value=998.0)
        with (
            patch.object(main, "soundscape_path", return_value=str(self.path)),
            patch.object(main, "run_publisher") as runner,
        ):
            main.publisher_process(None, gps, nullcontext(), stamp, [], StopEvent())
        recorder = runner.call_args.kwargs["record_result"]
        self.assertEqual(recorder.get_fix(), (12.5, 45.5, True, 998.0))
        self.assertEqual(gps, [12.5, 45.5, 1.0])


if __name__ == "__main__":
    unittest.main()
