import importlib.util
from queue import Queue
import unittest
from unittest.mock import MagicMock, patch

from _support import Counter, InputQueue, ROOT, StopEvent, main, np


def load_original():
    spec = importlib.util.spec_from_file_location(
        "original_noise_main", ROOT.parent / "Software/main.py"
    )
    module = importlib.util.module_from_spec(spec)
    # Read the preserved baseline without writing __pycache__ into Software/.
    source = (ROOT.parent / "Software/main.py").read_text(encoding="utf-8")
    exec(compile(source, spec.origin, "exec"), module.__dict__)
    return module


class AnalysisTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.original = load_original()

    def test_actual_dsp_output_matches_original(self):
        rng = np.random.default_rng(7)
        x = rng.normal(0.0, 1000.0, main.SAMPLE_RATE).astype(np.float32)
        args = (main.SAMPLE_RATE, main.OCTAVE_FRACTION, main.OCTAVE_ORDER, main.FREQ_LIMITS)
        old = self.original.OctaveFilterBank(*args)
        new = main.OctaveFilterBank(*args)
        self.assertEqual(old.freq, new.freq)
        np.testing.assert_array_equal(
            old.filter_signal_to_leq_bands(x), new.filter_signal_to_leq_bands(x)
        )

    def analyze(self, module, modes, queue_size=0):
        stop = StopEvent()
        output = Queue(maxsize=queue_size)
        packets = [
            {
                "raw_samples": np.ones(main.SAMPLES_SHORT, dtype=np.float32),
                "calib": 1.25,
                "batt": 73.5,
                "calib_mode": mode,
            }
            for mode in modes
            for _ in range(main.PACKETS_PER_SECOND)
        ]
        bank = MagicMock()
        bank.freq = list(range(31))
        # Tests exercise real aggregation/mode logic, with a deterministic filter boundary.
        bank.filter_signal_to_leq_bands.side_effect = [
            np.arange(31.0) + 40 + i % 3 for i in range(len(modes))
        ]
        count = Counter()
        with (
            patch.object(module, "OctaveFilterBank", return_value=bank),
            patch.object(module.time, "strftime", return_value="12:00:00"),
        ):
            with self.assertLogs(level="INFO"):
                module.octave_leq_analyzer_process(
                    InputQueue(packets, stop), output, "A", "C", "second", count, stop
                )
        return list(output.queue), count.value

    def test_second_minute_and_mode_transition_results_match_original(self):
        for modes in ([1, 1], [0] * 60, [0] * 30 + [1] + [0] * 60):
            with self.subTest(seconds=len(modes)):
                self.assertEqual(self.analyze(main, modes), self.analyze(self.original, modes))

    def test_full_result_queue_keeps_existing_drop_policy(self):
        for modes in ([1, 1], [0] * 120):
            with self.subTest(seconds=len(modes)):
                self.assertEqual(
                    self.analyze(main, modes, 1), self.analyze(self.original, modes, 1)
                )

    def test_unexpected_queue_failure_is_not_silently_swallowed(self):
        stop = StopEvent()
        with self.assertLogs(level="INFO"):
            with self.assertRaises(OSError):
                main.octave_leq_analyzer_process(
                    InputQueue([OSError("queue closed")], stop),
                    Queue(),
                    "A",
                    "C",
                    "second",
                    Counter(),
                    stop,
                )


class LifecycleTests(unittest.TestCase):
    def run_main(self, *, disabled_gps=False, failed_worker=None, startup_failure=False):
        processes = []
        events = []

        def process_factory(**kwargs):
            process = MagicMock()
            process.name = kwargs["name"]
            process.pid = None
            process.exitcode = 1

            def start():
                if startup_failure and process.name == "SerialReader":
                    raise OSError("startup failed")
                process.pid = len(processes)
                events.append(process.name)

            process.start.side_effect = start
            process.is_alive.return_value = process.name != failed_worker
            processes.append(process)
            return process

        def sleep(seconds):
            events.append(seconds)
            if seconds == 1 and failed_worker is None:
                raise KeyboardInterrupt

        queues = [MagicMock(), MagicMock()]
        stop = StopEvent()
        with (
            patch.object(main.mp, "set_start_method"),
            patch.object(main.mp, "Process", side_effect=process_factory),
            patch.object(main.mp, "Queue", side_effect=queues),
            patch.object(main.mp, "Event", return_value=stop),
            patch.object(main.time, "sleep", side_effect=sleep),
            patch.object(main, "GPS_ENABLED", not disabled_gps),
        ):
            with self.assertLogs(level="INFO"):
                if startup_failure:
                    with self.assertRaises(OSError):
                        main.main()
                elif failed_worker:
                    with self.assertRaisesRegex(RuntimeError, "monitoring worker"):
                        main.main()
                else:
                    main.main()
        self.assertTrue(stop.is_set())
        for queue in queues:
            queue.close.assert_called_once()
            queue.join_thread.assert_called_once()
        return processes, events

    def test_worker_startup_order_delays_and_shutdown(self):
        processes, events = self.run_main()
        self.assertEqual(
            events[:7], ["GpsReader", 0.5, "SerialReader", 0.3, "OctaveAnalyzer", 0.2, "Publisher"]
        )
        for process in processes:
            process.terminate.assert_called_once()
            self.assertEqual(process.join.call_count, 2)

    def test_each_required_worker_death_is_detected(self):
        for name in ("GpsReader", "SerialReader", "OctaveAnalyzer", "Publisher"):
            with self.subTest(name=name):
                self.run_main(failed_worker=name)

    def test_partial_startup_failure_cleans_started_workers_only(self):
        processes, _ = self.run_main(startup_failure=True)
        processes[0].join.assert_called()
        for process in processes[1:]:
            process.join.assert_not_called()


if __name__ == "__main__":
    unittest.main()
