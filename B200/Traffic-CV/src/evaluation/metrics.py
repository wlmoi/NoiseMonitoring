"""
B200-Traffic-CV — Evaluation Metrics
Full evaluation suite: detection, counting, speed and performance benchmarking.
"""
from __future__ import annotations

import csv
import time
from collections import defaultdict
from dataclasses import dataclass, field
from typing import Dict, List, Optional

import numpy as np


# ---------------------------------------------------------------------------
# Data-classes
# ---------------------------------------------------------------------------

@dataclass
class EvaluationResult:
    per_class_precision: Dict[int, float]
    per_class_recall: Dict[int, float]
    per_class_f1: Dict[int, float]
    per_class_support: Dict[int, int]
    macro_f1: float
    map50: float
    map50_95: float
    confusion_matrix: np.ndarray
    num_predictions: int
    num_ground_truth: int
    iou_threshold: float


@dataclass
class WAPEResult:
    wape: float
    absolute_errors: List[float]
    periods: List[dict]
    pass_fail: str  # "PASS" | "FAIL" | "NOT_EVALUABLE"


@dataclass
class MAEResult:
    mae_kmh: float
    num_samples: int
    pass_fail: str  # "PASS" | "FAIL" | "NOT_EVALUABLE"
    error_distribution: List[float]
    mean_error: float = 0.0
    std_error: float = 0.0
    median_error: float = 0.0
    p95_error: float = 0.0


@dataclass
class PeriodResult:
    period_id: int
    reference_count: int
    system_count: int
    motorcycle: int = 0
    car: int = 0
    van: int = 0
    heavy_vehicle: int = 0


@dataclass
class BenchmarkSummary:
    avg_fps: float
    median_latency_ms: float
    p95_latency_ms: float
    dropped_frames: int
    total_frames: int
    elapsed_s: float
    per_stage_ms: Dict[str, float]


# ---------------------------------------------------------------------------
# DetectionEvaluator
# ---------------------------------------------------------------------------

class DetectionEvaluator:
    """Evaluates object detection predictions against ground truth."""

    VALID_STAGES = {
        "decode", "preprocess", "inference", "postprocess",
        "tracking", "counting", "speed", "aggregation", "visualization", "end_to_end",
    }

    @staticmethod
    def compute_iou(box1: list, box2: list) -> float:
        """Compute IoU between two boxes in xyxy format (vectorized with numpy)."""
        b1 = np.array(box1, dtype=float)
        b2 = np.array(box2, dtype=float)

        inter_x1 = np.maximum(b1[0], b2[0])
        inter_y1 = np.maximum(b1[1], b2[1])
        inter_x2 = np.minimum(b1[2], b2[2])
        inter_y2 = np.minimum(b1[3], b2[3])

        inter_w = np.maximum(0.0, inter_x2 - inter_x1)
        inter_h = np.maximum(0.0, inter_y2 - inter_y1)
        inter_area = inter_w * inter_h

        area1 = (b1[2] - b1[0]) * (b1[3] - b1[1])
        area2 = (b2[2] - b2[0]) * (b2[3] - b2[1])
        union_area = area1 + area2 - inter_area

        if union_area <= 0:
            return 0.0
        return float(inter_area / union_area)

    @staticmethod
    def compute_precision_recall_f1(tp: int, fp: int, fn: int):
        """Return (precision, recall, f1) from raw counts."""
        precision = tp / (tp + fp) if (tp + fp) > 0 else 0.0
        recall = tp / (tp + fn) if (tp + fn) > 0 else 0.0
        if precision + recall > 0:
            f1 = 2 * precision * recall / (precision + recall)
        else:
            f1 = 0.0
        return precision, recall, f1

    @staticmethod
    def compute_macro_f1(per_class_f1: Dict[int, float]) -> float:
        """Macro-average F1 across all classes."""
        if not per_class_f1:
            return 0.0
        return float(np.mean(list(per_class_f1.values())))

    def _match_predictions(
        self,
        predictions: List[dict],
        ground_truth: List[dict],
        iou_threshold: float,
    ):
        """
        Greedy one-to-one matching by descending confidence.
        Returns (matched_pred_indices, matched_gt_indices, tp_classes, fp_classes, fn_classes).
        """
        # Sort predictions by descending confidence
        sorted_preds = sorted(
            enumerate(predictions), key=lambda x: x[1].get("confidence", 0.0), reverse=True
        )

        matched_gt = set()
        matched_pred = set()

        tp_records = []  # (pred_class, gt_class)
        fp_classes = []
        fn_classes = []

        for pred_idx, pred in sorted_preds:
            best_iou = -1.0
            best_gt_idx = -1
            for gt_idx, gt in enumerate(ground_truth):
                if gt_idx in matched_gt:
                    continue
                iou = self.compute_iou(pred["bbox_xyxy"], gt["bbox_xyxy"])
                if iou >= iou_threshold and iou > best_iou:
                    best_iou = iou
                    best_gt_idx = gt_idx

            if best_gt_idx >= 0:
                matched_gt.add(best_gt_idx)
                matched_pred.add(pred_idx)
                tp_records.append((pred["class_id"], ground_truth[best_gt_idx]["class_id"]))
            else:
                fp_classes.append(pred["class_id"])

        for gt_idx, gt in enumerate(ground_truth):
            if gt_idx not in matched_gt:
                fn_classes.append(gt["class_id"])

        return tp_records, fp_classes, fn_classes

    def evaluate(
        self,
        predictions: List[dict],
        ground_truth: List[dict],
        iou_threshold: float = 0.5,
    ) -> EvaluationResult:
        """Full detection evaluation at a single IoU threshold."""
        all_classes = set()
        for item in predictions + ground_truth:
            all_classes.add(item["class_id"])

        tp_records, fp_classes, fn_classes = self._match_predictions(
            predictions, ground_truth, iou_threshold
        )

        # Accumulate per-class counts
        tp_per_class: Dict[int, int] = defaultdict(int)
        fp_per_class: Dict[int, int] = defaultdict(int)
        fn_per_class: Dict[int, int] = defaultdict(int)

        for pred_cls, gt_cls in tp_records:
            if pred_cls == gt_cls:
                tp_per_class[pred_cls] += 1
            else:
                fp_per_class[pred_cls] += 1
                fn_per_class[gt_cls] += 1

        for cls in fp_classes:
            fp_per_class[cls] += 1
        for cls in fn_classes:
            fn_per_class[cls] += 1

        per_class_precision: Dict[int, float] = {}
        per_class_recall: Dict[int, float] = {}
        per_class_f1: Dict[int, float] = {}
        per_class_support: Dict[int, int] = {}

        for cls in all_classes:
            tp = tp_per_class[cls]
            fp = fp_per_class[cls]
            fn = fn_per_class[cls]
            p, r, f = self.compute_precision_recall_f1(tp, fp, fn)
            per_class_precision[cls] = p
            per_class_recall[cls] = r
            per_class_f1[cls] = f
            per_class_support[cls] = sum(
                1 for gt in ground_truth if gt["class_id"] == cls
            )

        macro_f1 = self.compute_macro_f1(per_class_f1)
        map50 = self.compute_map50(predictions, ground_truth)
        map50_95 = self.compute_map50_95(predictions, ground_truth)
        cm = self.confusion_matrix(predictions, ground_truth)

        return EvaluationResult(
            per_class_precision=per_class_precision,
            per_class_recall=per_class_recall,
            per_class_f1=per_class_f1,
            per_class_support=per_class_support,
            macro_f1=macro_f1,
            map50=map50,
            map50_95=map50_95,
            confusion_matrix=cm,
            num_predictions=len(predictions),
            num_ground_truth=len(ground_truth),
            iou_threshold=iou_threshold,
        )

    def _compute_ap(
        self,
        predictions: List[dict],
        ground_truth: List[dict],
        iou_threshold: float,
        class_id: int,
    ) -> float:
        """Compute Average Precision for a single class at a single IoU threshold."""
        cls_preds = [p for p in predictions if p["class_id"] == class_id]
        cls_gt = [g for g in ground_truth if g["class_id"] == class_id]

        if not cls_gt:
            return 0.0

        cls_preds_sorted = sorted(
            cls_preds, key=lambda x: x.get("confidence", 0.0), reverse=True
        )

        matched_gt = set()
        tps = []
        fps = []

        for pred in cls_preds_sorted:
            best_iou = -1.0
            best_gt_idx = -1
            for gi, gt in enumerate(cls_gt):
                if gi in matched_gt:
                    continue
                iou = self.compute_iou(pred["bbox_xyxy"], gt["bbox_xyxy"])
                if iou >= iou_threshold and iou > best_iou:
                    best_iou = iou
                    best_gt_idx = gi

            if best_gt_idx >= 0:
                matched_gt.add(best_gt_idx)
                tps.append(1)
                fps.append(0)
            else:
                tps.append(0)
                fps.append(1)

        cum_tp = np.cumsum(tps)
        cum_fp = np.cumsum(fps)
        recalls = cum_tp / len(cls_gt)
        precisions = cum_tp / (cum_tp + cum_fp + 1e-9)

        # 11-point interpolation
        ap = 0.0
        for t in np.linspace(0, 1, 11):
            prec = precisions[recalls >= t]
            ap += (np.max(prec) if len(prec) > 0 else 0.0) / 11.0

        return float(ap)

    def compute_map50(self, predictions: List[dict], ground_truth: List[dict]) -> float:
        """Compute mAP at IoU=0.50."""
        all_classes = set(p["class_id"] for p in predictions) | set(
            g["class_id"] for g in ground_truth
        )
        if not all_classes:
            return 0.0
        aps = [self._compute_ap(predictions, ground_truth, 0.5, c) for c in all_classes]
        return float(np.mean(aps))

    def compute_map50_95(self, predictions: List[dict], ground_truth: List[dict]) -> float:
        """Compute mAP averaged over IoU thresholds 0.50:0.05:0.95."""
        all_classes = set(p["class_id"] for p in predictions) | set(
            g["class_id"] for g in ground_truth
        )
        if not all_classes:
            return 0.0
        thresholds = np.arange(0.5, 1.0, 0.05)
        aps_all = []
        for thresh in thresholds:
            aps = [self._compute_ap(predictions, ground_truth, thresh, c) for c in all_classes]
            aps_all.append(np.mean(aps))
        return float(np.mean(aps_all))

    def confusion_matrix(
        self,
        predictions: List[dict],
        ground_truth: List[dict],
        num_classes: int = 4,
    ) -> np.ndarray:
        """
        Build confusion matrix (num_classes x num_classes).
        Rows = ground truth class, columns = predicted class.
        Unmatched GTs count as FN (not shown in matrix for simplicity).
        """
        cm = np.zeros((num_classes, num_classes), dtype=int)
        tp_records, fp_classes, fn_classes = self._match_predictions(
            predictions, ground_truth, iou_threshold=0.5
        )
        for pred_cls, gt_cls in tp_records:
            if 0 <= gt_cls < num_classes and 0 <= pred_cls < num_classes:
                cm[gt_cls][pred_cls] += 1
        return cm


# ---------------------------------------------------------------------------
# CountingEvaluator
# ---------------------------------------------------------------------------

class CountingEvaluator:
    """Evaluates vehicle counting accuracy using WAPE metric."""

    MIN_PERIODS = 10

    @staticmethod
    def _compute_wape(system_counts: List[int], reference_counts: List[int]) -> float:
        """WAPE = sum(|sys-ref|) / sum(ref) * 100."""
        total_ref = sum(reference_counts)
        if total_ref == 0:
            return float("inf")
        total_abs_err = sum(abs(s - r) for s, r in zip(system_counts, reference_counts))
        return total_abs_err / total_ref * 100.0

    def evaluate_wape(
        self,
        system_counts: List[int],
        reference_counts: List[int],
        wape_threshold: float = 10.0,
    ) -> WAPEResult:
        """Evaluate WAPE; returns NOT_EVALUABLE if fewer than MIN_PERIODS."""
        if len(reference_counts) < self.MIN_PERIODS:
            return WAPEResult(
                wape=float("nan"),
                absolute_errors=[],
                periods=[],
                pass_fail="NOT_EVALUABLE",
            )

        abs_errors = [abs(s - r) for s, r in zip(system_counts, reference_counts)]
        wape = self._compute_wape(system_counts, reference_counts)
        pass_fail = "PASS" if wape <= wape_threshold else "FAIL"

        periods = [
            {"period_index": i, "system": system_counts[i], "reference": reference_counts[i]}
            for i in range(len(reference_counts))
        ]

        return WAPEResult(
            wape=wape,
            absolute_errors=abs_errors,
            periods=periods,
            pass_fail=pass_fail,
        )

    def evaluate_periods(
        self,
        periods: List[PeriodResult],
        wape_threshold: float = 10.0,
    ) -> WAPEResult:
        """Evaluate WAPE from a list of PeriodResult objects."""
        system_counts = [p.system_count for p in periods]
        reference_counts = [p.reference_count for p in periods]
        return self.evaluate_wape(system_counts, reference_counts, wape_threshold)


# ---------------------------------------------------------------------------
# SpeedEvaluator
# ---------------------------------------------------------------------------

class SpeedEvaluator:
    """Evaluates speed estimation accuracy using MAE metric."""

    MIN_SAMPLES = 30
    SPEED_MIN_KMH = 10.0
    SPEED_MAX_KMH = 80.0

    def evaluate_mae(
        self,
        estimated: List[float],
        reference: List[float],
        mae_threshold_kmh: float = 5.0,
    ) -> MAEResult:
        """Evaluate MAE; returns NOT_EVALUABLE if fewer than MIN_SAMPLES."""
        if len(estimated) < self.MIN_SAMPLES:
            return MAEResult(
                mae_kmh=float("nan"),
                num_samples=len(estimated),
                pass_fail="NOT_EVALUABLE",
                error_distribution=[],
            )

        # Filter to reference range
        valid_pairs = [
            (e, r) for e, r in zip(estimated, reference)
            if self.SPEED_MIN_KMH <= r <= self.SPEED_MAX_KMH
        ]
        if not valid_pairs:
            return MAEResult(
                mae_kmh=float("nan"),
                num_samples=0,
                pass_fail="NOT_EVALUABLE",
                error_distribution=[],
            )

        abs_errors = [abs(e - r) for e, r in valid_pairs]
        mae = float(np.mean(abs_errors))
        pass_fail = "PASS" if mae <= mae_threshold_kmh else "FAIL"

        return MAEResult(
            mae_kmh=mae,
            num_samples=len(valid_pairs),
            pass_fail=pass_fail,
            error_distribution=abs_errors,
            mean_error=mae,
            std_error=float(np.std(abs_errors)),
            median_error=float(np.median(abs_errors)),
            p95_error=float(np.percentile(abs_errors, 95)),
        )

    def generate_comparison_csv(
        self,
        estimated: List[float],
        reference: List[float],
        output_path: str,
    ) -> None:
        """Write per-sample comparison to a CSV file."""
        abs_errors = [abs(e - r) for e, r in zip(estimated, reference)]
        with open(output_path, "w", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(["sample_id", "estimated_kmh", "reference_kmh", "abs_error_kmh"])
            for i, (e, r, err) in enumerate(zip(estimated, reference, abs_errors)):
                writer.writerow([i, e, r, err])


# ---------------------------------------------------------------------------
# PerformanceBenchmark
# ---------------------------------------------------------------------------

class PerformanceBenchmark:
    """Records per-stage frame processing times and computes FPS / latency stats."""

    VALID_STAGES = {
        "decode", "preprocess", "inference", "postprocess",
        "tracking", "counting", "speed", "aggregation", "visualization", "end_to_end",
    }

    def __init__(self) -> None:
        self._stage_times: Dict[str, List[float]] = defaultdict(list)
        self._frame_times: List[float] = []  # end-to-end per frame
        self._dropped_frames: int = 0
        self._total_frames: int = 0
        self._start_time: float = time.monotonic()
        self._last_frame_time: float = time.monotonic()
        self._effective_fps: float = 0.0

    def record_frame_time(self, stage: str, duration_ms: float) -> None:
        """Record processing time for a pipeline stage."""
        self._stage_times[stage].append(duration_ms)
        if stage == "end_to_end":
            self._frame_times.append(duration_ms)
            self._total_frames += 1
            now = time.monotonic()
            interval = max(now - self._last_frame_time, 1e-6)
            instant_fps = 1000.0 / duration_ms if duration_ms > 0 else 0.0
            wall_fps = 1.0 / interval
            self._effective_fps = (
                instant_fps if not self._effective_fps
                else (0.75 * self._effective_fps + 0.25 * wall_fps)
            )
            self._last_frame_time = now

    def compute_fps(self, elapsed_seconds: float, frame_count: int) -> float:
        """Compute frames-per-second."""
        if elapsed_seconds <= 0:
            return 0.0
        return frame_count / elapsed_seconds

    def get_summary(self) -> BenchmarkSummary:
        """Return aggregated benchmark statistics."""
        elapsed_s = time.monotonic() - self._start_time

        if self._frame_times:
            median_latency = float(np.median(self._frame_times))
            p95_latency = float(np.percentile(self._frame_times, 95))
            avg_fps = float(
                getattr(self, "_effective_fps", 0.0)
                or self.compute_fps(elapsed_s, len(self._frame_times))
            )
        else:
            median_latency = 0.0
            p95_latency = 0.0
            avg_fps = 0.0

        per_stage = {
            stage: float(np.mean(times))
            for stage, times in self._stage_times.items()
            if times
        }

        return BenchmarkSummary(
            avg_fps=avg_fps,
            median_latency_ms=median_latency,
            p95_latency_ms=p95_latency,
            dropped_frames=self._dropped_frames,
            total_frames=self._total_frames,
            elapsed_s=elapsed_s,
            per_stage_ms=per_stage,
        )

    def reset(self) -> None:
        """Reset all recorded measurements."""
        self._stage_times.clear()
        self._frame_times.clear()
        self._dropped_frames = 0
        self._total_frames = 0
        self._start_time = time.monotonic()
        self._last_frame_time = time.monotonic()
        self._effective_fps = 0.0
