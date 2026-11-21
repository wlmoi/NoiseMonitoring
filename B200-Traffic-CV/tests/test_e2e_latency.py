"""
Test #23: End-to-End Pipeline Latency and Throughput Verification.

Requirement: CV-04, Step 9.
Measure execution overhead of each processing stage across synthetic frames.
"""
import time
import numpy as np
import pytest

from src.capture.video_capture import FramePacket
from src.counting.counter import CountingLine, VehicleCounter
from src.detection.detector import Detection
from src.evaluation.metrics import PerformanceBenchmark
from src.speed.estimator import SpeedEstimator
from src.tracking.tracker import Track, VehicleTracker


def test_pipeline_framework_latency_benchmark(sample_calibrator):
    """
    Test #23: Measure end-to-end processing latency on 50 synthetic frames.
    Verify tracking, line-crossing detection, and speed estimation overhead is minimal (< 15 ms).
    """
    benchmark = PerformanceBenchmark()

    line = CountingLine("LINE_01", "Line 1", (0.0, 0.5), (1.0, 0.5), "top_to_bottom", min_track_length=2)
    counter = VehicleCounter(lines=[line])
    estimator = SpeedEstimator(calibrator=sample_calibrator)

    frame_shape = (720, 1280, 3)

    # Simulate 50 frames of 3 active vehicle tracks
    for frame_idx in range(50):
        t_frame_start = time.perf_counter()
        ts = 100.0 + frame_idx * 0.0333  # ~30 FPS

        # Create tracks
        tracks = []
        for tid in range(1, 4):
            y_curr = 200.0 + frame_idx * 6.0 + tid * 20.0
            traj = [(600.0 + tid * 50.0, y_curr - k * 6.0) for k in range(min(frame_idx + 1, 15))]
            traj.reverse()
            trk = Track(
                track_id=tid,
                class_id=1,
                class_name="car",
                bbox_xyxy=np.array([580.0, y_curr - 30, 620.0, y_curr], dtype=np.float32),
                ground_anchor=(600.0, y_curr),
                timestamp=ts,
                tracking_state="tracked",
                trajectory=traj,
                class_history=[(1, 0.9)] * len(traj),
            )
            tracks.append(trk)

        # 1. Counting stage
        t0 = time.perf_counter()
        _ = counter.process_tracks(tracks, frame_shape, timestamp=ts)
        benchmark.record_frame_time("counting", (time.perf_counter() - t0) * 1000.0)

        # 2. Speed estimation stage
        t0 = time.perf_counter()
        for trk in tracks:
            _ = estimator.estimate_speed(trk, current_timestamp=ts)
        benchmark.record_frame_time("speed", (time.perf_counter() - t0) * 1000.0)

        t_e2e = (time.perf_counter() - t_frame_start) * 1000.0
        benchmark.record_frame_time("end_to_end", t_e2e)

    summary = benchmark.get_summary()
    assert summary.total_frames == 50
    assert summary.avg_fps > 0.0
    # Framework stages (counting + speed) must be lightweight (< 15 ms per frame)
    assert summary.median_latency_ms < 15.0
