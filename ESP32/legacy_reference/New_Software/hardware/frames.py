"""Decode the existing little-endian USB protocol without retaining ESP32 location fields."""

import math
import struct

import numpy as np


def decode_audio_frame(frame, *, header_fmt, sample_count, start_marker, end_marker, logger):
    """Return the legacy audio packet dictionary or raise ValueError for corrupt data."""
    header_size = struct.calcsize(header_fmt)
    if len(frame) != header_size + sample_count * 4 + 4:
        raise ValueError("Invalid audio frame length")
    header = struct.unpack_from(header_fmt, frame)
    if (
        header[0] != start_marker
        or struct.unpack_from("<I", frame, len(frame) - 4)[0] != end_marker
    ):
        raise ValueError("Invalid audio frame markers")
    calib, batt, calib_mode = header[4:7]
    if not math.isfinite(calib) or not math.isfinite(calib_mode):
        raise ValueError("Non-finite audio metadata")
    # NaN battery was already normalized to zero; cover infinities as invalid too.
    if not math.isfinite(batt):
        batt = 0.0
    samples = np.frombuffer(frame, dtype="<f4", count=sample_count, offset=header_size).copy()
    if not np.isfinite(samples).all():
        raise ValueError("Non-finite audio samples")
    if calib == 0.0:
        logger.warning(
            "calib=0.0 received from ESP32 — using 1.0. Check NVS or calibration firmware."
        )
        calib = 1.0
    return {
        "raw_samples": samples,
        "calib": float(calib),
        "batt": float(batt),
        "calib_mode": int(round(calib_mode)),
    }
