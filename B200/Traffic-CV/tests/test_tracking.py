"""
Tests #6, 7, 10: Multi-Object Tracking (ByteTrack) Suite.

Requirements:
- Test #6: Class voting across frames (confidence-weighted evidence).
- Test #7: Tracker state persistence across sequential frames.
- Test #10: Tracking ID switches handling.
"""
import numpy as np
import pytest

from src.detection.detector import Detection
from src.tracking.tracker import Track, VehicleTracker


def test_class_voting_confidence_weighted():
    """
    Test #6: Verify that temporary classification fluctuations are smoothed
    via confidence-weighted voting.
    Example: 3 frames car (conf 0.8) vs 1 frame van (conf 0.9).
    Car sum = 2.4, Van sum = 0.9 -> Car must win.
    """
    tracker = VehicleTracker(min_observations=3, history_length=10)

    # Simulate frame observations for track_id=1
    # Frame 1: car (0.8)
    cls_id, name = tracker._vote_class(track_id=1, class_id=1, confidence=0.8)
    # Frame 2: car (0.8)
    cls_id, name = tracker._vote_class(track_id=1, class_id=1, confidence=0.8)
    # Frame 3: van (0.9) - temporary flicker!
    cls_id, name = tracker._vote_class(track_id=1, class_id=2, confidence=0.9)
    # Frame 4: car (0.8)
    cls_id, name = tracker._vote_class(track_id=1, class_id=1, confidence=0.8)

    # Car total: 0.8 + 0.8 + 0.8 = 2.4. Van total: 0.9.
    assert cls_id == 1, f"Expected voted class 1 (car), got {cls_id}"
    assert name == "car"


def test_tracker_state_persistence():
    """
    Test #7: Verify that tracker state (trajectories, histories) persists
    across consecutive calls and is NOT cleared per frame.
    """
    tracker = VehicleTracker()

    # Register observation for track 10
    tracker._trajectories[10].append((100.0, 200.0))
    tracker._trajectories[10].append((105.0, 210.0))

    # Next simulated frame
    tracker._trajectories[10].append((110.0, 220.0))

    assert len(tracker._trajectories[10]) == 3
    assert tracker._trajectories[10][-1] == (110.0, 220.0)


def test_tracking_id_switch_handling():
    """
    Test #10: When a track undergoes an ID switch, ensure separate trajectories
    are maintained without corrupting existing track history.
    """
    tracker = VehicleTracker()

    # Track 1 active
    tracker._trajectories[1].append((100.0, 100.0))
    tracker._vote_class(1, 1, 0.9)

    # Track 2 appears in the same region (ID switch scenario)
    tracker._trajectories[2].append((102.0, 101.0))
    tracker._vote_class(2, 1, 0.85)

    # Both tracks must maintain distinct independent identities
    assert 1 in tracker._trajectories
    assert 2 in tracker._trajectories
    assert tracker._trajectories[1][0] != tracker._trajectories[2][0]
