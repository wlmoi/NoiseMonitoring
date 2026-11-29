"""Explicit, additive feature switches; the existing main.py configuration is untouched."""

import os


def calibration_path():
    return os.environ.get("NOISE_CALIBRATION_PROFILE") or None


def soundscape_path():
    return os.environ.get("NOISE_SOUNDSCAPE_FILE") or None
