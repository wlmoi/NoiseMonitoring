"""
Pytest configuration and shared fixtures for B200-Traffic-CV.
"""
import os
import sys
from pathlib import Path

# Ensure B200-Traffic-CV and project root are in sys.path
PROJECT_ROOT = Path(__file__).resolve().parent.parent
if str(PROJECT_ROOT) not in sys.path:
    sys.path.insert(0, str(PROJECT_ROOT))

# Safe environment variables for ultralytics and matplotlib
os.environ.setdefault("YOLO_CONFIG_DIR", str(PROJECT_ROOT / ".ultralytics"))
os.environ.setdefault("MPLCONFIGDIR", str(PROJECT_ROOT / ".matplotlib"))

import numpy as np
import pytest

from src.calibration.calibrator import CalibrationData, Calibrator
from src.counting.counter import CountingLine, CrossingEvent
from src.detection.detector import Detection
from src.tracking.tracker import Track


@pytest.fixture
def sample_frame() -> np.ndarray:
    """Fixture providing a synthetic 1280x720 RGB8 image."""
    return np.zeros((720, 1280, 3), dtype=np.uint8)


@pytest.fixture
def sample_detection() -> Detection:
    """Fixture providing a single vehicle detection."""
    return Detection(
        bbox_xyxy=np.array([100.0, 150.0, 250.0, 300.0], dtype=np.float32),
        class_id=1,
        class_name="car",
        confidence=0.85,
        frame_id=1,
        timestamp=100.0,
    )


@pytest.fixture
def sample_track() -> Track:
    """Fixture providing an active Track with 10-frame trajectory."""
    traj = [(100.0 + i * 2.0, 200.0 + i * 5.0) for i in range(10)]
    return Track(
        track_id=42,
        class_id=1,
        class_name="car",
        bbox_xyxy=np.array([118.0, 245.0, 168.0, 295.0], dtype=np.float32),
        ground_anchor=(143.0, 295.0),
        timestamp=100.3,
        tracking_state="tracked",
        trajectory=traj,
        class_history=[(1, 0.85)] * 10,
    )


@pytest.fixture
def sample_counting_line() -> CountingLine:
    """Fixture providing a horizontal counting line across image middle."""
    return CountingLine(
        id="LINE_TEST",
        name="Test Line",
        start_norm=(0.0, 0.5),
        end_norm=(1.0, 0.5),
        direction="top_to_bottom",
        min_track_length=3,
        cooldown_frames=5,
    )


@pytest.fixture
def sample_calibrator() -> Calibrator:
    """
    Fixture providing a known 10m x 10m planar homography calibrator.
    Image coords: (100, 100), (500, 100), (500, 500), (100, 500)
    World coords: (0, 0), (10, 0), (10, 10), (0, 10) in meters.
    """
    img_pts = [(100.0, 100.0), (500.0, 100.0), (500.0, 500.0), (100.0, 500.0)]
    wld_pts = [(0.0, 0.0), (10.0, 0.0), (10.0, 10.0), (0.0, 10.0)]
    return Calibrator.compute_homography(img_pts, wld_pts, resolution=(1280, 720))
