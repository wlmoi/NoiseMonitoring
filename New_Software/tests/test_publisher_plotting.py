import json
import logging
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import MagicMock, patch

from _support import InputQueue, StopEvent, main, result_packet
from config.telemetry import FREQUENCY_KEYS, NOMINAL_LABELS
from services.publisher import run_publisher
from services.telemetry import build_payload
from ui import plotting


class PublisherTests(unittest.TestCase):
    def setUp(self):
        self.stop = StopEvent()
        self.client = MagicMock()
        self.client.publish.return_value.rc = 0
        self.mqtt = SimpleNamespace(Client=MagicMock(return_value=self.client), MQTT_ERR_SUCCESS=0)
        self.plot = MagicMock()
        self.get_gps = MagicMock(return_value=(12.5, -45.25, True))

    def run_publisher(self, results, plots=()):
        with self.assertLogs("publisher", level="INFO") as logs:
            run_publisher(
                InputQueue(results, self.stop),
                None,
                None,
                plots,
                self.stop,
                mqtt=self.mqtt,
                host=main.MQTT_HOST,
                port=main.MQTT_PORT,
                topic=main.MQTT_TOPIC,
                get_gps=self.get_gps,
                plot_result=self.plot,
            )
        return "\n".join(logs.output)

    def test_payload_schema_coordinates_and_qos_preserved_without_logging_location(self):
        logs = self.run_publisher([result_packet()])
        self.client.connect.assert_called_once_with("localhost", 1883, 60)
        call = self.client.publish.call_args
        self.assertEqual(call.args[0], "kebisingan/alat1")
        self.assertEqual(call.kwargs, {"qos": 1})
        payload = json.loads(call.args[1])
        self.assertEqual(
            list(payload),
            [
                "no_dev",
                "tanda",
                "leq_total_weighted_a",
                "leq_total_weighted_c",
                "calib_mode",
                "leq_total",
                "lat",
                "lon",
                "gps_valid",
                "batt",
                *FREQUENCY_KEYS,
            ],
        )
        self.assertEqual(
            (payload["lat"], payload["lon"], payload["gps_valid"]), (12.5, -45.25, True)
        )
        self.assertEqual(payload["no_dev"], "dev_001")
        self.assertTrue(all(payload[key] == 50.0 for key in FREQUENCY_KEYS))
        self.assertNotIn("12.5", logs)
        self.assertNotIn("-45.25", logs)
        self.client.loop_start.assert_called_once()
        self.client.loop_stop.assert_called_once()
        self.client.disconnect.assert_called_once()

    def test_no_fix_payload_remains_backward_compatible(self):
        self.get_gps.return_value = (0.0, 0.0, False)
        self.run_publisher([result_packet()])
        payload = json.loads(self.client.publish.call_args.args[1])
        self.assertEqual((payload["lat"], payload["lon"], payload["gps_valid"]), (0.0, 0.0, False))

    def test_paho_version_two_and_one_construction(self):
        version = object()
        self.mqtt.CallbackAPIVersion = SimpleNamespace(VERSION2=version)
        self.run_publisher([])
        self.mqtt.Client.assert_called_once_with(callback_api_version=version)
        del self.mqtt.CallbackAPIVersion
        self.mqtt.Client.reset_mock()
        self.stop.clear()
        self.run_publisher([])
        self.mqtt.Client.assert_called_once_with()

    def test_plot_is_only_called_once_at_requested_second(self):
        self.run_publisher([result_packet(1), result_packet(2), result_packet(2)], plots=[2])
        self.plot.assert_called_once()
        self.assertEqual(self.plot.call_args.args[0]["second"], 2)
        self.assertEqual(self.client.publish.call_count, 3)

    def test_connection_failure_closes_client_and_preserves_local_plotting(self):
        self.client.connect.side_effect = OSError("sensitive credentials")
        logs = self.run_publisher([result_packet()], plots=[1])
        self.assertNotIn("sensitive credentials", logs)
        self.client.publish.assert_not_called()
        self.plot.assert_called_once()
        self.client.loop_stop.assert_called_once()
        self.client.disconnect.assert_called_once()

    def test_publish_status_and_exception_are_reported_safely(self):
        self.client.publish.side_effect = [SimpleNamespace(rc=4), OSError("sensitive location")]
        logs = self.run_publisher([result_packet(1), result_packet(2)])
        self.assertIn("status=4", logs)
        self.assertIn("MQTT publish failed (OSError)", logs)
        self.assertNotIn("sensitive location", logs)

    def test_invalid_result_does_not_kill_publisher(self):
        broken = result_packet()
        broken["leq_bands_raw"] = [float("nan")] * 31
        logs = self.run_publisher([broken, {}, result_packet()])
        self.assertIn("Result rejected", logs)
        self.client.publish.assert_called_once()

    def test_unexpected_queue_failure_propagates_after_cleanup(self):
        with self.assertRaisesRegex(RuntimeError, "^Publisher failed unexpectedly$"):
            self.run_publisher([OSError("sensitive details")])
        self.client.loop_stop.assert_called_once()
        self.client.disconnect.assert_called_once()

    def test_cleanup_failure_does_not_prevent_disconnect(self):
        self.client.loop_stop.side_effect = RuntimeError("sensitive cleanup details")
        logs = self.run_publisher([])
        self.assertIn("MQTT cleanup failed (RuntimeError)", logs)
        self.assertNotIn("sensitive cleanup details", logs)
        self.client.disconnect.assert_called_once()

    def test_payload_rejects_invalid_band_count_and_numeric_fields(self):
        for changes in (
            {"leq_bands_raw": []},
            {"leq_total_raw": float("inf")},
            {"batt": "invalid"},
        ):
            result = result_packet()
            result.update(changes)
            with self.assertRaises(ValueError):
                build_payload(result, 12.5, -45.25, True)


class PlotTests(unittest.TestCase):
    def test_failed_save_closes_figure_without_leaking_error_details(self):
        before = plotting.plt.get_fignums()
        with patch("matplotlib.figure.Figure.savefig", side_effect=OSError("private path")):
            with self.assertLogs("test_plot", level="ERROR") as logs:
                plotting.plot_result(
                    result_packet(), NOMINAL_LABELS, logging.getLogger("test_plot"), 60
                )
        self.assertEqual(plotting.plt.get_fignums(), before)
        self.assertNotIn("private path", "\n".join(logs.output))

    def test_minute_title_matches_duration_and_filename_unchanged(self):
        with patch("matplotlib.figure.Figure.savefig", autospec=True) as save:
            plotting.plot_result(
                result_packet(second=60, mode="minute"),
                NOMINAL_LABELS,
                logging.getLogger("test_plot"),
                60,
            )
        figure, filename = save.call_args.args[:2]
        self.assertIn("[60-second]", figure.axes[0].get_title())
        self.assertEqual(filename, "leq_minute_s60.png")
        self.assertEqual(len(figure.axes[0].patches), 31)
        self.assertFalse(plotting.plt.fignum_exists(figure.number))

    def test_actual_png_render(self):
        from _support import ROOT

        # Keep every generated verification artifact inside New_Software.
        destination = ROOT / ".cache/plot-check"
        destination.mkdir(parents=True, exist_ok=True)
        original_save = plotting.matplotlib.figure.Figure.savefig

        def save_here(fig, filename, **kwargs):
            return original_save(fig, destination / filename, **kwargs)

        with patch("matplotlib.figure.Figure.savefig", autospec=True, side_effect=save_here):
            plotting.plot_result(
                result_packet(), NOMINAL_LABELS, logging.getLogger("test_plot"), 60
            )
        output = Path(destination / "leq_second_s1.png").read_bytes()
        self.assertTrue(output.startswith(b"\x89PNG\r\n\x1a\n"))
        self.assertGreater(len(output), 10000)


if __name__ == "__main__":
    unittest.main()
