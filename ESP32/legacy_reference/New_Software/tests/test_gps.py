import sys
import unittest
from unittest.mock import patch

from _support import FakeSerial, StopEvent, main
from geolocation import gps
import pynmea2


def gga(quality="1", latitude="1230.000", longitude="04515.000"):
    """Synthetic test sentence, never a deployed fallback or captured user location."""
    return (
        str(
            pynmea2.GGA(
                "GP",
                "GGA",
                (
                    "120000",
                    latitude,
                    "N",
                    longitude,
                    "W",
                    quality,
                    "08",
                    "0.9",
                    "10.0",
                    "M",
                    "0.0",
                    "M",
                    "",
                    "",
                ),
            )
        )
        + "\r\n"
    ).encode()


class GpsTests(unittest.TestCase):
    def setUp(self):
        self.state = gps.make_gps_state()

    def run_reader(self, chunks, **options):
        stop = StopEvent()
        device = FakeSerial(chunks, stop)
        with patch.object(gps.serial, "Serial", return_value=device) as factory:
            with self.assertLogs("gps_reader", level="DEBUG") as logs:
                gps.run_gps_reader(
                    *self.state,
                    stop,
                    port=main.GPS_PORT,
                    baud=main.GPS_BAUD,
                    enabled=True,
                    **options,
                )
        factory.assert_called_once_with(main.GPS_PORT, main.GPS_BAUD, timeout=1)
        self.assertEqual(device.closed, 1)
        return "\n".join(logs.output)

    def test_valid_fix_format_and_no_coordinate_logs(self):
        logs = self.run_reader([gga()])
        self.assertEqual(gps.gps_get(*self.state[:2]), (12.5, -45.25, True))
        for sensitive in ("12.5", "-45.25", "1230.000", "04515.000", "$GPGGA"):
            self.assertNotIn(sensitive, logs)

    def test_timeout_and_unavailable_fix_preserve_last_fix(self):
        gps.gps_set(*self.state, 12.5, -45.25)
        last_time = self.state[2].value
        self.run_reader([b"", gga(quality="0"), b"not NMEA\n"])
        self.assertEqual(gps.gps_get(*self.state[:2]), (12.5, -45.25, True))
        self.assertEqual(self.state[2].value, last_time)

    def test_no_fix_retains_existing_invalid_initial_state(self):
        self.run_reader([b"", gga(quality="0")])
        self.assertEqual(gps.gps_get(*self.state[:2]), (0.0, 0.0, False))

    def test_malformed_sentences_do_not_kill_reader(self):
        self.run_reader(
            [
                b"$GPGGA,broken*00\r\n",
                gga(quality="bad"),
                gga(latitude="9999.000"),
                gga(latitude="bad"),
                gga(),
            ]
        )
        self.assertEqual(gps.gps_get(*self.state[:2]), (12.5, -45.25, True))

    def test_non_gga_sentence_is_ignored(self):
        sentence = str(
            pynmea2.RMC("GP", "RMC", ("120000", "V", "", "", "", "", "", "", "010100", "", ""))
        ).encode()
        self.run_reader([sentence])
        self.assertFalse(gps.gps_get(*self.state[:2])[2])

    def test_permission_or_missing_device_retry_is_interruptible_and_private(self):
        for error in (
            PermissionError("secret-coordinate"),
            gps.serial.SerialException("secret-token"),
        ):
            stop = StopEvent(stop_on_wait=True)
            with patch.object(gps.serial, "Serial", side_effect=error) as factory:
                with self.assertLogs("gps_reader", level="ERROR") as logs:
                    gps.run_gps_reader(
                        *self.state, stop, port=main.GPS_PORT, baud=main.GPS_BAUD, enabled=True
                    )
            factory.assert_called_once()
            self.assertEqual(stop.waits, [10])
            self.assertNotIn("secret-", "\n".join(logs.output))

    def test_disconnect_reopens_and_closes_both_handles(self):
        stop = StopEvent()
        first = FakeSerial([gps.serial.SerialException("private")], stop)
        second = FakeSerial([gga()], stop)
        with (
            patch.object(gps.serial, "Serial", side_effect=[first, second]),
            self.assertLogs("gps_reader"),
        ):
            gps.run_gps_reader(
                *self.state, stop, port=main.GPS_PORT, baud=main.GPS_BAUD, enabled=True
            )
        self.assertEqual(stop.waits, [2])
        self.assertEqual((first.closed, second.closed), (1, 1))
        self.assertTrue(gps.gps_get(*self.state[:2])[2])

    def test_unexpected_failure_is_sanitized_and_closes_handle(self):
        stop = StopEvent()
        device = FakeSerial([RuntimeError("private NMEA data")], stop)
        with (
            patch.object(gps.serial, "Serial", return_value=device),
            self.assertLogs("gps_reader") as logs,
        ):
            with self.assertRaisesRegex(RuntimeError, "^GPS reader failed unexpectedly$"):
                gps.run_gps_reader(
                    *self.state, stop, port=main.GPS_PORT, baud=main.GPS_BAUD, enabled=True
                )
        self.assertEqual(device.closed, 1)
        self.assertNotIn("private NMEA data", "\n".join(logs.output))

    def test_unsupported_dependency_and_disabled_configuration(self):
        for enabled in (True, False):
            with (
                patch.dict(sys.modules, {"pynmea2": None}),
                patch.object(gps.serial, "Serial") as factory,
            ):
                with self.assertLogs("gps_reader", level="WARNING"):
                    gps.run_gps_reader(
                        *self.state,
                        StopEvent(),
                        port=main.GPS_PORT,
                        baud=main.GPS_BAUD,
                        enabled=enabled,
                    )
            factory.assert_not_called()

    def test_legacy_wrapper_preserves_continuous_mode_and_config(self):
        stop = StopEvent()
        with patch.object(main, "run_gps_reader") as run:
            main.gps_reader_process(*self.state, stop, update_interval=3, read_timeout=4)
        run.assert_called_once_with(
            *self.state, stop, port=main.GPS_PORT, baud=main.GPS_BAUD, enabled=main.GPS_ENABLED
        )


if __name__ == "__main__":
    unittest.main()
