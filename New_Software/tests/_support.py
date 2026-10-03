"""Test-only fixtures; no hardware, broker or live location is accessed."""

from collections import deque
from contextlib import nullcontext
import os
from pathlib import Path
from queue import Empty
import struct
import sys
import threading

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
os.environ.setdefault("MPLCONFIGDIR", str(ROOT / ".cache/matplotlib"))

import numpy as np  # noqa: E402
import main  # noqa: E402


class StopEvent(threading.Event):
    def __init__(self, stop_on_wait=False):
        super().__init__()
        self.waits = []
        self.stop_on_wait = stop_on_wait

    def wait(self, timeout=None):
        self.waits.append(timeout)
        if self.stop_on_wait:
            self.set()
        return self.is_set()


class Counter:
    def __init__(self, value=0):
        self.value = value

    def get_lock(self):
        return nullcontext()


class InputQueue:
    def __init__(self, items, stop):
        self.items = deque(items)
        self.stop = stop

    def get(self, timeout=None):
        if not self.items:
            self.stop.set()
            raise Empty
        item = self.items.popleft()
        if isinstance(item, Exception):
            raise item
        return item


class FakeSerial:
    def __init__(self, chunks, stop):
        self.chunks = deque(chunks)
        self.stop = stop
        self.is_open = True
        self.closed = 0

    def read(self, size=None):
        if not self.chunks:
            self.stop.set()
            return b""
        value = self.chunks.popleft()
        if isinstance(value, Exception):
            raise value
        return value

    readline = read

    def close(self):
        self.closed += 1
        self.is_open = False


def audio_frame(calib=1.0, batt=75.0, mode=1.0, samples=None):
    if samples is None:
        samples = np.arange(main.SAMPLES_SHORT, dtype="<f4")
    return (
        struct.pack(main.HEADER_FMT, main.FRAME_START_MARKER, 125, 0.0, 0.0, calib, batt, mode)
        + np.asarray(samples, dtype="<f4").tobytes()
        + struct.pack("<I", main.FRAME_END_MARKER)
    )


def result_packet(second=1, mode="second"):
    return {
        "leq_total_weighted_a": 60.0,
        "leq_total_weighted_c": 62.0,
        "leq_total_raw": 63.0,
        "leq_bands_raw": [50.0] * 31,
        "freq_bands": list(range(1, 32)),
        "display_mode": mode,
        "timestamp": "12:00:00",
        "batt": 75.0,
        "second": second,
        "label": f"Second #{second}",
        "gain": 1.0,
        "calib_mode": 1,
    }
