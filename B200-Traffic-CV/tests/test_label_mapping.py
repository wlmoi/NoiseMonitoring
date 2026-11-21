"""
Test #1: Four-class label mapping verification.
Requirement: CV-01. Exactly 4 vehicle classes with exact names.
"""
from src.detection.detector import VehicleDetector


def test_four_class_label_mapping():
    """Verify that detector defines exactly four vehicle classes with B200 class names."""
    class_names = VehicleDetector.CLASS_NAMES
    assert len(class_names) == 4, f"Expected 4 vehicle classes, got {len(class_names)}"
    assert class_names[0] == "motorcycle"
    assert class_names[1] == "car"
    assert class_names[2] == "van"
    assert class_names[3] == "heavy_vehicle"
    assert set(class_names.keys()) == {0, 1, 2, 3}


def test_coco_remapping_validity():
    """Verify that COCO class IDs map exclusively into the four valid B200 classes."""
    mapping = VehicleDetector.COCO_TO_B200
    for coco_cls, b200_cls in mapping.items():
        assert b200_cls in VehicleDetector.CLASS_NAMES
