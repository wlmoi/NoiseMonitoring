import logging
import random
from queue import Queue
import unittest
from unittest.mock import patch

from _support import Counter, FakeSerial, StopEvent, audio_frame, main, np
from hardware.frames import decode_audio_frame
from utils.ring_buffer import RingBuffer


class BufferTests(unittest.TestCase):
    def test_partial_overflow_discards_oldest_bytes(self):
        ring = RingBuffer(8)
        ring.extend(b"abcdef")
        ring.extend(b"ghij")
        self.assertEqual(ring.get_bytes(8), b"cdefghij")

    def test_empty_search_does_not_find_stale_bytes(self):
        ring = RingBuffer(8)
        ring.extend(b"abcdefgh")
        ring.consume(8)
        self.assertEqual(ring.find(b"ab"), -1)

    def test_random_operations_match_bounded_byte_sequence(self):
        rng = random.Random(21)
        ring = RingBuffer(17)
        expected = b""
        for _ in range(1000):
            if rng.random() < 0.7:
                chunk = rng.randbytes(rng.randrange(35))
                ring.extend(chunk)
                expected = (expected + chunk)[-17:]
            else:
                count = rng.randrange(len(expected) + 1)
                ring.consume(count)
                expected = expected[count:]
            self.assertEqual(ring.get_bytes(len(ring)), expected)
            self.assertEqual(len(ring), len(expected))
            self.assertEqual(ring.find(b"ab"), expected.find(b"ab"))

    def test_invalid_bounds_rejected_without_mutation(self):
        for capacity in (0, -1, 1.5):
            with self.assertRaises(ValueError):
                RingBuffer(capacity)
        ring = RingBuffer(8)
        ring.extend(b"ab")
        for count in (-1, 3):
            with self.assertRaises(ValueError):
                ring.consume(count)
        with self.assertRaises(ValueError):
            ring.get_bytes(-1)
        self.assertIsNone(ring.get_bytes(3))
        self.assertEqual(ring.get_bytes(2), b"ab")


class FrameTests(unittest.TestCase):
    def decode(self, frame):
        return decode_audio_frame(
            frame,
            header_fmt=main.HEADER_FMT,
            sample_count=main.SAMPLES_SHORT,
            start_marker=main.FRAME_START_MARKER,
            end_marker=main.FRAME_END_MARKER,
            logger=logging.getLogger("test_frame"),
        )

    def test_existing_packet_format_and_samples(self):
        frame = audio_frame(calib=1.25, batt=64.5, mode=1.0)
        packet = self.decode(frame)
        self.assertEqual(set(packet), {"raw_samples", "calib", "batt", "calib_mode"})
        self.assertEqual((packet["calib"], packet["batt"], packet["calib_mode"]), (1.25, 64.5, 1))
        np.testing.assert_array_equal(packet["raw_samples"], np.arange(main.SAMPLES_SHORT))
        self.assertTrue(packet["raw_samples"].flags.owndata)

    def test_existing_zero_calibration_and_nan_battery_fallback(self):
        with self.assertLogs("test_frame", level="WARNING"):
            packet = self.decode(audio_frame(calib=0.0, batt=float("nan")))
        self.assertEqual(packet["calib"], 1.0)
        self.assertEqual(packet["batt"], 0.0)

    def test_corruption_and_nonfinite_values_rejected(self):
        frame = audio_frame()
        frames = [
            frame[:-1],
            b"xxxx" + frame[4:],
            frame[:-4] + b"xxxx",
            audio_frame(calib=float("nan")),
            audio_frame(mode=float("inf")),
            audio_frame(samples=np.full(main.SAMPLES_SHORT, np.nan)),
        ]
        for item in frames:
            with self.subTest(length=len(item)), self.assertRaises(ValueError):
                self.decode(item)

    def test_usb_reader_recovers_after_junk_and_split_frames(self):
        stop = StopEvent()
        frame = audio_frame()
        serial = FakeSerial([b"garbage" + frame[:2], frame[2:1000], frame[1000:]], stop)
        output = Queue()
        counts = [Counter() for _ in range(3)]
        with patch.object(main.serial, "Serial", return_value=serial) as factory:
            main.serial_reader_process(output, *counts, stop)
        factory.assert_called_once_with(main.UART_PORT, main.UART_BAUD, timeout=0)
        self.assertEqual([c.value for c in counts], [1, 0, 0])
        self.assertEqual(output.get_nowait()["calib_mode"], 1)
        self.assertEqual(serial.closed, 1)

    def test_usb_reader_counts_corruption_and_queue_overflow(self):
        stop = StopEvent()
        frame = audio_frame()
        serial = FakeSerial([audio_frame(calib=float("nan")), frame, frame], stop)
        output = Queue(maxsize=1)
        counts = [Counter() for _ in range(3)]
        with (
            patch.object(main.serial, "Serial", return_value=serial),
            self.assertLogs(level="WARNING"),
        ):
            main.serial_reader_process(output, *counts, stop)
        self.assertEqual([c.value for c in counts], [1, 1, 1])
        self.assertEqual(serial.closed, 1)

    def test_usb_open_retry_can_be_cancelled(self):
        stop = StopEvent(stop_on_wait=True)
        counts = [Counter() for _ in range(3)]
        with patch.object(
            main.serial, "Serial", side_effect=main.serial.SerialException("private")
        ):
            with self.assertLogs(level="ERROR") as logs:
                main.serial_reader_process(Queue(), *counts, stop)
        self.assertEqual(stop.waits, [main.SERIAL_RECONNECT_DELAY_SEC])
        self.assertNotIn("private", "\n".join(logs.output))


if __name__ == "__main__":
    unittest.main()
