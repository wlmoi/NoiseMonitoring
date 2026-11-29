"""Real process-boundary checks with a pre-cancelled reader; no serial port is opened."""

import multiprocessing as mp
import unittest

from _support import main


class SpawnTests(unittest.TestCase):
    def test_legacy_gps_entry_point_is_spawn_safe_and_cancellation_preserves_state(self):
        context = mp.get_context("spawn")
        state = main.make_gps_state()
        stop = context.Event()
        stop.set()
        worker = context.Process(target=main.gps_reader_process, args=(*state, stop))
        worker.start()
        try:
            worker.join(timeout=15)
            self.assertFalse(worker.is_alive(), "Pre-cancelled GPS worker did not exit")
            self.assertEqual(worker.exitcode, 0)
            self.assertEqual(main.gps_get(*state[:2]), (0.0, 0.0, False))
        finally:
            if worker.is_alive():
                worker.terminate()
                worker.join(timeout=5)
            worker.close()


if __name__ == "__main__":
    unittest.main()
