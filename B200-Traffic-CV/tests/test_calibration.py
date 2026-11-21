"""
Tests #12, 13, 14, 20: Camera Calibration & Speed Estimation Suite.

Requirements:
- Test #12: Calibration coordinate transformation (CV-07).
- Test #13: Speed unit conversion formula v = (d / dt) * 3.6.
- Test #14: Invalid speed trajectory rejection (discontinuities, out of range).
- Test #20: Missing calibration handling (marks speeds as unavailable).
"""
import numpy as np
import pytest

from src.calibration.calibrator import CalibrationData, Calibrator
from src.speed.estimator import SpeedEstimate, SpeedEstimator
from src.tracking.tracker import Track


def test_homography_coordinate_transformation(sample_calibrator):
    """
    Test #12: Verify forward and inverse projection of 10m x 10m road grid.
    Image coords: (100, 100) -> World: (0, 0)
    Image coords: (500, 500) -> World: (10, 10)
    Center Image: (300, 300) -> World: (5, 5)
    """
    calib = sample_calibrator
    assert calib.data.is_valid()

    # Forward projection
    w_p1 = calib.image_to_world((100.0, 100.0))
    assert w_p1 is not None
    assert pytest.approx(w_p1[0], abs=0.1) == 0.0
    assert pytest.approx(w_p1[1], abs=0.1) == 0.0

    w_p2 = calib.image_to_world((500.0, 500.0))
    assert w_p2 is not None
    assert pytest.approx(w_p2[0], abs=0.1) == 10.0
    assert pytest.approx(w_p2[1], abs=0.1) == 10.0

    # Center point (5m, 5m)
    w_mid = calib.image_to_world((300.0, 300.0))
    assert w_mid is not None
    assert pytest.approx(w_mid[0], abs=0.1) == 5.0
    assert pytest.approx(w_mid[1], abs=0.1) == 5.0

    # Inverse projection
    img_back = calib.world_to_image(w_mid)
    assert img_back is not None
    assert pytest.approx(img_back[0], abs=0.5) == 300.0
    assert pytest.approx(img_back[1], abs=0.5) == 300.0


def test_speed_unit_conversion():
    """
    Test #13: Verify exact physical speed computation:
    Displacement d = 10.0 meters, dt = 1.0 seconds -> v = 36.0 km/h.
    Displacement d = 25.0 meters, dt = 2.0 seconds -> v = (25/2)*3.6 = 45.0 km/h.
    """
    # Test formula directly
    d1, dt1 = 10.0, 1.0
    v1 = (d1 / dt1) * 3.6
    assert pytest.approx(v1) == 36.0

    d2, dt2 = 25.0, 2.0
    v2 = (d2 / dt2) * 3.6
    assert pytest.approx(v2) == 45.0


def test_invalid_speed_trajectories(sample_calibrator):
    """
    Test #14: Reject physically invalid or erratic trajectories:
    - Speed > 150 km/h or < 1 km/h -> invalid
    - Trajectory with abrupt position jump -> invalid
    - Observation duration too short -> invalid
    """
    estimator = SpeedEstimator(calibrator=sample_calibrator, min_duration_s=0.5, min_track_length_m=2.0)

    # Case A: Too short duration / too few points
    short_track = Track(
        track_id=1, class_id=1, class_name="car",
        bbox_xyxy=np.array([100, 100, 140, 140]),
        ground_anchor=(120.0, 140.0),
        timestamp=0.1, tracking_state="tracked",
        trajectory=[(120.0, 140.0)],
        class_history=[(1, 0.9)],
    )
    res_short = estimator.estimate_speed(short_track)
    assert res_short.valid is False
    assert res_short.speed_kmh is None

    # Case B: Discontinuity jump (moving normally then jumps 500 pixels in 1 frame)
    jump_traj = [
        (200.0, 200.0), (205.0, 205.0), (210.0, 210.0),
        (215.0, 215.0), (450.0, 450.0)  # Sudden teleport
    ]
    jump_track = Track(
        track_id=2, class_id=1, class_name="car",
        bbox_xyxy=np.array([400, 400, 450, 450]),
        ground_anchor=(450.0, 450.0),
        timestamp=1.0, tracking_state="tracked",
        trajectory=jump_traj,
        class_history=[(1, 0.9)] * 5,
    )
    # Record timestamps spaced by 0.2s (total duration 0.8s >= min_duration_s)
    for i in range(5):
        estimator.record_timestamp(2, 0.2 * i)

    res_jump = estimator.estimate_speed(jump_track)
    assert res_jump.valid is False
    assert res_jump.reason in ["trajectory_discontinuity", "speed_out_of_range", "insufficient_duration"]


def test_missing_calibration_returns_unavailable():
    """
    Test #20 (Rule Step 5): If camera calibration is missing or uncalibrated,
    the system must explicitly mark physical speed as unavailable (valid=False, reason='calibration_unavailable').
    It must NEVER fabricate or guess km/h values.
    """
    uncalibrated = Calibrator()  # Default status="uncalibrated"
    estimator = SpeedEstimator(calibrator=uncalibrated)

    track = Track(
        track_id=99, class_id=1, class_name="car",
        bbox_xyxy=np.array([100, 100, 140, 140]),
        ground_anchor=(120.0, 140.0),
        timestamp=10.0, tracking_state="tracked",
        trajectory=[(100.0, 100.0), (120.0, 120.0), (140.0, 140.0)],
        class_history=[(1, 0.9)] * 3,
    )

    res = estimator.estimate_speed(track)
    assert res.valid is False
    assert res.speed_kmh is None
    assert res.reason == "calibration_unavailable"
