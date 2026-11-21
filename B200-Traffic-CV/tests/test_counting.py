"""
Tests #8, 9, 11: Vehicle Counting (Directional Line Crossing) Suite.

Requirements:
- Test #8: Duplicate line crossings prevention (CV-05).
- Test #9: Opposite-direction vehicle motion rejection.
- Test #11: Vehicle stops near or on counting line without crossing.
"""
import numpy as np
import pytest

from src.counting.counter import CountingLine, VehicleCounter
from src.tracking.tracker import Track


def create_mock_track(track_id: int, y_positions: list[float], class_id: int = 1) -> Track:
    """Helper creating a Track moving vertically along y_positions."""
    traj = [(640.0, y) for y in y_positions]
    curr_y = y_positions[-1]
    return Track(
        track_id=track_id,
        class_id=class_id,
        class_name="car",
        bbox_xyxy=np.array([600.0, curr_y - 40, 680.0, curr_y], dtype=np.float32),
        ground_anchor=(640.0, curr_y),
        timestamp=100.0,
        tracking_state="tracked",
        trajectory=traj,
        class_history=[(class_id, 0.9)] * len(y_positions),
    )


def test_no_duplicate_line_crossings(sample_counting_line):
    """
    Test #8: A vehicle crosses the virtual counting line. In subsequent frames,
    the counter MUST NOT increment again for the same (track_id, line_id).
    """
    counter = VehicleCounter(lines=[sample_counting_line])
    frame_shape = (720, 1280, 3)

    # Frame 1: Vehicle before line (y=300, line is at y=360 [0.5 * 720])
    track_f1 = create_mock_track(track_id=1, y_positions=[280.0, 300.0, 320.0])
    events_f1 = counter.process_tracks([track_f1], frame_shape, timestamp=10.0)
    assert len(events_f1) == 0

    # Frame 2: Vehicle crosses line (from y=320 to y=400)
    track_f2 = create_mock_track(track_id=1, y_positions=[280.0, 300.0, 320.0, 400.0])
    events_f2 = counter.process_tracks([track_f2], frame_shape, timestamp=10.1)
    assert len(events_f2) == 1
    assert events_f2[0].track_id == 1
    assert counter.get_cumulative_counts()["car"] == 1

    # Frame 3: Vehicle continues moving past line (y=450) -> MUST NOT be counted again!
    track_f3 = create_mock_track(track_id=1, y_positions=[280.0, 300.0, 320.0, 400.0, 450.0])
    events_f3 = counter.process_tracks([track_f3], frame_shape, timestamp=10.2)
    assert len(events_f3) == 0
    assert counter.get_cumulative_counts()["car"] == 1


def test_opposite_direction_rejection(sample_counting_line):
    """
    Test #9: Line configured for 'top_to_bottom'. A vehicle moving upwards
    (bottom_to_top, e.g. y=450 to y=300) must be rejected and not counted.
    """
    counter = VehicleCounter(lines=[sample_counting_line])
    frame_shape = (720, 1280, 3)

    # Vehicle starts below line (y=450) and moves upward to y=300 (crossing line at y=360)
    track_f1 = create_mock_track(track_id=2, y_positions=[500.0, 480.0, 450.0])
    counter.process_tracks([track_f1], frame_shape, timestamp=20.0)

    track_f2 = create_mock_track(track_id=2, y_positions=[500.0, 480.0, 450.0, 300.0])
    events = counter.process_tracks([track_f2], frame_shape, timestamp=20.1)

    assert len(events) == 0
    assert counter.get_cumulative_counts()["car"] == 0


def test_vehicle_stops_near_counting_line(sample_counting_line):
    """
    Test #11: A vehicle moves toward the counting line, stops right in front of it
    (or hovers on the edge without crossing through), and does not cross.
    Must NOT trigger a crossing event.
    """
    counter = VehicleCounter(lines=[sample_counting_line])
    frame_shape = (720, 1280, 3)

    # Hovering just before line at y=355 (line is at 360)
    for t_step in range(5):
        track = create_mock_track(track_id=3, y_positions=[340.0, 350.0, 355.0])
        events = counter.process_tracks([track], frame_shape, timestamp=30.0 + t_step * 0.1)
        assert len(events) == 0

    assert counter.get_cumulative_counts()["car"] == 0


def test_counter_reset_clears_session_state(sample_counting_line):
    counter = VehicleCounter(lines=[sample_counting_line])
    before = create_mock_track(
        track_id=9,
        y_positions=[280.0, 300.0, 320.0],
    )
    assert counter.process_tracks([before], (720, 1280, 3), timestamp=39.0) == []

    crossed = create_mock_track(
        track_id=9,
        y_positions=[280.0, 300.0, 320.0, 400.0],
    )
    assert len(counter.process_tracks([crossed], (720, 1280, 3), timestamp=40.0)) == 1

    counter.reset()

    assert counter.get_cumulative_counts() == {
        "motorcycle": 0,
        "car": 0,
        "van": 0,
        "heavy_vehicle": 0,
    }
    assert counter.get_all_events() == []
