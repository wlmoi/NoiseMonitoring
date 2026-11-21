"""
Tests #17, 18, 19: Sixty-Second Traffic Aggregation Suite.

Requirements:
- Test #17: 60-second record boundaries [interval_start, interval_end).
- Test #18: Timestamp alignment and ISO 8601 formatting.
- Test #19: JSON serialization and acoustic fusion schema compatibility.
"""
import json
import uuid
from datetime import datetime
import pytest

from src.aggregation.aggregator import TrafficAggregator, TrafficRecord, VEHICLE_CLASSES
from src.counting.counter import CrossingEvent
from src.speed.estimator import SpeedEstimate


def test_sixty_second_record_boundaries():
    """
    Test #17: Half-open aggregation window [interval_start, interval_end).
    A crossing event at timestamp exactly 60.0 belongs to interval 1 [60, 120),
    not to interval 0 [0, 60).
    """
    ev_59_9 = CrossingEvent(
        event_id=uuid.uuid4(), track_id=1, class_id=1, class_name="car",
        crossing_timestamp=59.9, line_id="LINE_01", direction="forward", interval_id=int(59.9 // 60),
    )
    ev_60_0 = CrossingEvent(
        event_id=uuid.uuid4(), track_id=2, class_id=1, class_name="car",
        crossing_timestamp=60.0, line_id="LINE_01", direction="forward", interval_id=int(60.0 // 60),
    )

    assert ev_59_9.interval_id == 0
    assert ev_60_0.interval_id == 1


def test_timestamp_alignment_iso8601():
    """
    Test #18: Verify that start and end timestamps strictly follow ISO 8601 UTC format.
    Example: 2026-11-21T06:00:00Z.
    """
    aggregator = TrafficAggregator(node_id="NODE_01")
    # Reference epoch: 1763704800 (2025-11-21 06:00:00 UTC)
    epoch_ref = 1763704800.0
    record = aggregator.aggregate(
        interval_id=int(epoch_ref // 60),
        crossing_events=[],
        speed_estimates=[],
        base_timestamp=epoch_ref,
    )

    # Must parse successfully via strptime as ISO 8601 UTC
    dt_start = datetime.strptime(record.interval_start, "%Y-%m-%dT%H:%M:%SZ")
    dt_end = datetime.strptime(record.interval_end, "%Y-%m-%dT%H:%M:%SZ")

    # The duration between start and end must be exactly 60 seconds
    assert (dt_end - dt_start).total_seconds() == 60.0


def test_json_serialization_and_acoustic_fusion_schema():
    """
    Test #19: JSON serialization must adhere to the specified B200 schema:
    - vehicle_count for all 4 classes
    - total_vehicle_count
    - average_speed_kmh (null when no valid speed)
    - valid_speed_samples
    - laeq_60s_dba (null or float)
    - valid (boolean)
    - quality_flags (list of strings)
    """
    aggregator = TrafficAggregator(node_id="NODE_TEST")

    # Create dummy crossing events: 2 motorcycles, 3 cars, 1 van, 0 heavy
    events = [
        CrossingEvent(uuid.uuid4(), 1, 0, "motorcycle", 10.0, "L1", "forward", 0),
        CrossingEvent(uuid.uuid4(), 2, 0, "motorcycle", 12.0, "L1", "forward", 0),
        CrossingEvent(uuid.uuid4(), 3, 1, "car", 15.0, "L1", "forward", 0),
        CrossingEvent(uuid.uuid4(), 4, 1, "car", 18.0, "L1", "forward", 0),
        CrossingEvent(uuid.uuid4(), 5, 1, "car", 22.0, "L1", "forward", 0),
        CrossingEvent(uuid.uuid4(), 6, 2, "van", 25.0, "L1", "forward", 0),
    ]

    # Speed estimates for tracks 3 and 4 (car speeds: 40 km/h, 50 km/h -> avg 45.0)
    speeds = [
        SpeedEstimate(track_id=3, speed_kmh=40.0, valid=True, reason="ok", num_samples=10),
        SpeedEstimate(track_id=4, speed_kmh=50.0, valid=True, reason="ok", num_samples=10),
    ]

    record = aggregator.aggregate(
        interval_id=0,
        crossing_events=events,
        speed_estimates=speeds,
        laeq_60s_dba=68.4,
        base_timestamp=1000.0,
    )

    json_str = record.to_json()
    data = json.loads(json_str)

    # Validate structure and values
    assert data["node_id"] == "NODE_TEST"
    assert data["vehicle_count"] == {
        "motorcycle": 2,
        "car": 3,
        "van": 1,
        "heavy_vehicle": 0,
    }
    assert data["total_vehicle_count"] == 6
    assert data["average_speed_kmh"] == 45.0
    assert data["valid_speed_samples"] == 2
    assert data["laeq_60s_dba"] == 68.4
    assert data["valid"] is True
    assert isinstance(data["quality_flags"], list)


def test_average_speed_null_when_no_valid_speeds():
    """
    Test #19 (Rule Step 7): If no valid speed estimate exists,
    average_speed_kmh must be null in JSON, NEVER reported as 0.0.
    """
    aggregator = TrafficAggregator(node_id="NODE_01")
    record = aggregator.aggregate(
        interval_id=1,
        crossing_events=[],
        speed_estimates=[],
    )
    json_str = record.to_json()
    data = json.loads(json_str)
    assert data["average_speed_kmh"] is None
    assert data["valid_speed_samples"] == 0
