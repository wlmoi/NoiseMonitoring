"""
Tests #3, 4, 5, 15, 16: Metrics and Evaluation Suite.

Requirements:
- Test #3: Macro-F1 and confusion matrix calculation (CV-02).
- Test #4: Prediction-to-ground-truth matching (one-to-one, IoU >= 0.5).
- Test #5: Missing and false vehicle detections.
- Test #15: WAPE calculation for vehicle counting (CV-05, CV-06).
- Test #16: MAE calculation for speed estimation (CV-07, CV-08).
"""
import numpy as np
import pytest

from src.evaluation.metrics import (
    CountingEvaluator,
    DetectionEvaluator,
    EvaluationResult,
    PeriodResult,
    SpeedEvaluator,
)


def test_iou_calculation():
    """Verify exact IoU computation under known geometric overlaps."""
    # Perfect overlap -> 1.0
    box_a = [10.0, 10.0, 50.0, 50.0]
    box_b = [10.0, 10.0, 50.0, 50.0]
    assert pytest.approx(DetectionEvaluator.compute_iou(box_a, box_b)) == 1.0

    # No overlap -> 0.0
    box_c = [60.0, 60.0, 100.0, 100.0]
    assert DetectionEvaluator.compute_iou(box_a, box_c) == 0.0

    # Half overlap: box_a is 40x40 (area 1600), box_d is [10, 10, 30, 50] (area 800)
    # Intersection = 20x40 = 800. Union = 1600. IoU = 800/1600 = 0.5
    box_d = [10.0, 10.0, 30.0, 50.0]
    assert pytest.approx(DetectionEvaluator.compute_iou(box_a, box_d)) == 0.5


def test_macro_f1_and_confusion_matrix_calculation():
    """
    Test #3: Verify Macro-F1 and confusion matrix across 4 classes with known TP/FP/FN.
    """
    evaluator = DetectionEvaluator()

    # Synthetic predictions and ground truths for 4 classes (0: motorcycle, 1: car, 2: van, 3: heavy_vehicle)
    ground_truth = [
        {"bbox_xyxy": [10, 10, 50, 50], "class_id": 0},
        {"bbox_xyxy": [100, 100, 150, 150], "class_id": 1},
        {"bbox_xyxy": [200, 200, 260, 260], "class_id": 2},
        {"bbox_xyxy": [300, 300, 400, 400], "class_id": 3},
    ]

    # Perfect predictions
    predictions = [
        {"bbox_xyxy": [10, 10, 50, 50], "class_id": 0, "confidence": 0.95},
        {"bbox_xyxy": [100, 100, 150, 150], "class_id": 1, "confidence": 0.90},
        {"bbox_xyxy": [200, 200, 260, 260], "class_id": 2, "confidence": 0.88},
        {"bbox_xyxy": [300, 300, 400, 400], "class_id": 3, "confidence": 0.92},
    ]

    res = evaluator.evaluate(predictions, ground_truth, iou_threshold=0.5)
    assert pytest.approx(res.macro_f1) == 1.0
    for c in range(4):
        assert pytest.approx(res.per_class_f1[c]) == 1.0
        assert res.per_class_support[c] == 1


def test_prediction_to_gt_matching_and_class_confusion():
    """
    Test #4: One-to-one matching where one vehicle is classified as the wrong class.
    A ground truth car predicted as a van must produce 1 FP for van and 1 FN for car.
    """
    evaluator = DetectionEvaluator()
    ground_truth = [
        {"bbox_xyxy": [100, 100, 150, 150], "class_id": 1},  # True: car
    ]
    predictions = [
        {"bbox_xyxy": [100, 100, 150, 150], "class_id": 2, "confidence": 0.85},  # Pred: van
    ]

    res = evaluator.evaluate(predictions, ground_truth, iou_threshold=0.5)
    # Class 1 (car): TP=0, FN=1 -> F1=0.0
    assert res.per_class_f1[1] == 0.0
    # Class 2 (van): TP=0, FP=1 -> F1=0.0
    assert res.per_class_f1[2] == 0.0
    assert res.macro_f1 == 0.0


def test_missing_and_false_detections():
    """
    Test #5: Missing detections (all FN) and False alarms (all FP).
    """
    evaluator = DetectionEvaluator()

    # Case A: 5 ground truth vehicles, 0 predictions -> all FN, Recall = 0.0
    gt = [{"bbox_xyxy": [i * 50, 10, i * 50 + 40, 50], "class_id": 1} for i in range(5)]
    res_empty_pred = evaluator.evaluate([], gt, iou_threshold=0.5)
    assert res_empty_pred.per_class_recall[1] == 0.0
    assert res_empty_pred.per_class_f1[1] == 0.0

    # Case B: 0 ground truth, 5 predictions -> all FP, Precision = 0.0
    preds = [{"bbox_xyxy": [i * 50, 10, i * 50 + 40, 50], "class_id": 1, "confidence": 0.8} for i in range(5)]
    res_empty_gt = evaluator.evaluate(preds, [], iou_threshold=0.5)
    assert res_empty_gt.per_class_precision[1] == 0.0
    assert res_empty_gt.per_class_f1[1] == 0.0


def test_wape_calculation_ten_periods():
    """
    Test #15: Vehicle counting WAPE verification with exactly 10 periods.
    WAPE formula = sum(|system - reference|) / sum(reference) * 100%
    Target: WAPE <= 15%.
    """
    evaluator = CountingEvaluator()

    # 10 test periods of 5 minutes each
    reference_counts = [50, 60, 45, 70, 55, 65, 40, 50, 60, 55]  # sum = 550
    # System counts with minor variations: total error = 25 -> WAPE = 25/550 * 100 = 4.55%
    system_counts = [52, 58, 46, 68, 56, 63, 41, 51, 62, 54]

    periods = [
        PeriodResult(period_id=i + 1, reference_count=r, system_count=s)
        for i, (r, s) in enumerate(zip(reference_counts, system_counts))
    ]

    res = evaluator.evaluate_periods(periods)
    assert res.pass_fail == "PASS"
    assert res.wape <= 15.0
    expected_wape = sum(abs(s - r) for s, r in zip(system_counts, reference_counts)) / sum(reference_counts) * 100.0
    assert pytest.approx(res.wape, rel=1e-3) == expected_wape


def test_wape_not_evaluable_fewer_than_ten_periods():
    """
    Test #15 (Rule CV-06): If fewer than 10 periods are supplied, report NOT_EVALUABLE.
    """
    evaluator = CountingEvaluator()
    few_periods = [PeriodResult(period_id=i, reference_count=50, system_count=48) for i in range(5)]
    res = evaluator.evaluate_periods(few_periods)
    assert res.pass_fail == "NOT_EVALUABLE"


def test_mae_calculation_thirty_samples():
    """
    Test #16: Speed MAE calculation with >= 30 paired samples in reference range 10-80 km/h.
    MAE = (1/n) * sum(|v_system - v_ref|)
    Target: MAE <= 8 km/h.
    """
    evaluator = SpeedEvaluator()

    # Generate 35 valid test samples within 10-80 km/h
    np.random.seed(42)
    reference_speeds = [float(round(np.random.uniform(20.0, 75.0), 1)) for _ in range(35)]
    # Predictions within ±3 km/h error
    errors = np.random.uniform(-3.0, 3.0, size=35)
    estimated_speeds = [float(round(r + e, 1)) for r, e in zip(reference_speeds, errors)]

    res = evaluator.evaluate_mae(estimated_speeds, reference_speeds)
    assert res.pass_fail == "PASS"
    assert res.mae_kmh <= 8.0
    expected_mae = float(np.mean([abs(e - r) for e, r in zip(estimated_speeds, reference_speeds)]))
    assert pytest.approx(res.mae_kmh, rel=1e-3) == expected_mae


def test_mae_not_evaluable_fewer_than_thirty_samples():
    """
    Test #16 (Rule CV-08): If fewer than 30 samples are provided, report NOT_EVALUABLE.
    """
    evaluator = SpeedEvaluator()
    res = evaluator.evaluate_mae([30.0, 40.0], [32.0, 39.0])
    assert res.pass_fail == "NOT_EVALUABLE"
