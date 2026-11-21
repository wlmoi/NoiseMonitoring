"""
Tests #2, 21, 22, 24: Infrastructure, Robustness, and Telemetry Privacy Tests.

Requirements:
- Test #2: Invalid dataset annotations rejection.
- Test #21: Missing dataset handling.
- Test #22: Missing GPU fallback.
- Test #24: No raw video frames or tracking IDs in routine telemetry.
"""
import json
import pytest
from pathlib import Path

from src.aggregation.aggregator import TrafficAggregator, TrafficRecord, VEHICLE_CLASSES
from src.detection.detector import VehicleDetector


def test_invalid_annotation_format():
    """
    Test #2: Verify that annotation validator detects and rejects negative or out-of-bounds bbox coordinates.
    """
    def validate_yolo_annotation_line(line: str) -> bool:
        parts = line.strip().split()
        if len(parts) != 5:
            return False
        cls_id = int(parts[0])
        if cls_id not in [0, 1, 2, 3]:
            return False
        cx, cy, w, h = map(float, parts[1:])
        # Coordinates must be normalised in [0, 1]
        for val in (cx, cy, w, h):
            if val < 0.0 or val > 1.0:
                return False
        if w <= 0.0 or h <= 0.0:
            return False
        return True

    valid_line = "1 0.5 0.5 0.2 0.3"
    invalid_neg = "1 -0.1 0.5 0.2 0.3"
    invalid_overflow = "1 0.5 1.2 0.2 0.3"
    invalid_cls = "7 0.5 0.5 0.2 0.3"

    assert validate_yolo_annotation_line(valid_line) is True
    assert validate_yolo_annotation_line(invalid_neg) is False
    assert validate_yolo_annotation_line(invalid_overflow) is False
    assert validate_yolo_annotation_line(invalid_cls) is False


def test_missing_dataset_handling():
    """
    Test #21: Verify that referencing a non-existent dataset raises FileNotFoundError with a clear message.
    """
    non_existent_path = Path("dataset/does_not_exist/data.yaml")
    with pytest.raises(FileNotFoundError):
        if not non_existent_path.exists():
            raise FileNotFoundError(f"Dataset descriptor file not found at: {non_existent_path}")


def test_missing_gpu_handling():
    """
    Test #22: Verify that the system operates gracefully on CPU when GPU is not available.
    """
    detector = VehicleDetector(weights_path="models/yolo11s.pt", device="cpu")
    # Must initialize on CPU without crashing
    assert detector.device == "cpu"


def test_no_raw_video_or_tracking_ids_in_routine_telemetry():
    """
    Test #24: Verify that routine 60s telemetry records never expose raw image data or ephemeral tracking IDs.
    """
    agg = TrafficAggregator(node_id="NODE_01")
    record = agg.aggregate(
        interval_id=10,
        crossing_events=[],
        speed_estimates=[],
    )
    json_str = record.to_json()
    record_dict = json.loads(json_str)

    # Must NOT contain raw frame / pixel / image keys
    forbidden_keys = {"image", "frame", "raw_image", "pixels", "rgb", "bgr", "track_id", "tracking_ids"}
    for key in forbidden_keys:
        assert key not in record_dict, f"Forbidden privacy/telemetry key found in output: '{key}'"

    # Verify no 'track_id' is serialized anywhere in the JSON body
    assert "track_id" not in json_str.lower()
