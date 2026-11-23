"""
B200-Traffic-CV — Performance Benchmarking Script

Measures and compares actual inference and end-to-end processing throughput
for YOLO11s (baseline) and YOLO11n (lightweight alternative).

Requirements: CV-04, Step 7, Section 9.
"""
from __future__ import annotations

import argparse
import json
import logging
import os
import sys
import time
from pathlib import Path

# Add project root to sys.path
PROJECT_ROOT = Path(__file__).resolve().parent.parent
if str(PROJECT_ROOT) not in sys.path:
    sys.path.insert(0, str(PROJECT_ROOT))

# Safe environment variables
os.environ.setdefault("YOLO_CONFIG_DIR", str(PROJECT_ROOT / ".ultralytics"))
os.environ.setdefault("MPLCONFIGDIR", str(PROJECT_ROOT / ".matplotlib"))

import cv2
import numpy as np

from src.capture.video_capture import FramePacket
from src.pipeline import TrafficPipeline

logging.basicConfig(level=logging.INFO, format="%(asctime)s [%(levelname)s] %(message)s")
logger = logging.getLogger(__name__)


def benchmark_model(weights_path: str, num_frames: int = 150, device: str = "cpu") -> dict:
    """Run end-to-end benchmark for a specific model checkpoint."""
    logger.info("==================================================")
    logger.info("BENCHMARKING: %s on device=%s (%d frames)", weights_path, device, num_frames)
    logger.info("==================================================")

    # Temporary config override
    pipeline = TrafficPipeline(config_dir="configs")
    pipeline.initialize()
    if pipeline.detector is not None:
        pipeline.detector.weights_path = Path(weights_path)
        pipeline.detector.device = device
        pipeline.detector.load()
        if pipeline.tracker is not None and pipeline.detector.raw_model is not None:
            pipeline.tracker.set_model(pipeline.detector.raw_model)

    # Generate synthetic 1280x720 frames simulating real traffic stream
    frame_latencies_ms = []
    inference_latencies_ms = []
    tracking_latencies_ms = []

    # Warm-up (5 frames)
    dummy = np.zeros((720, 1280, 3), dtype=np.uint8)
    for _ in range(5):
        pkt = FramePacket(frame_id=0, capture_timestamp=0.0, image=dummy, source_id="bench")
        _ = pipeline.process_frame(pkt, render_visualization=False)

    t_start_total = time.perf_counter()

    for i in range(num_frames):
        ts = 100.0 + i * 0.0333
        # Create synthetic frame with noise and mock vehicle shapes
        frame = np.zeros((720, 1280, 3), dtype=np.uint8)
        # Add road texture
        frame[300:720, :] = 40
        # Add moving rectangle to trigger detections if model is active
        vx = int((i * 8) % 1100)
        vy = int(350 + (i * 2) % 300)
        cv2.rectangle(frame, (vx, vy), (vx + 120, vy + 70), (120, 120, 120), -1)

        pkt = FramePacket(frame_id=i, capture_timestamp=ts, image=frame, source_id="bench")

        t0 = time.perf_counter()
        res = pipeline.process_frame(pkt, render_visualization=False)
        t_elapsed_ms = (time.perf_counter() - t0) * 1000.0

        frame_latencies_ms.append(t_elapsed_ms)
        inference_latencies_ms.append(pipeline.detector.latest_inference_time_ms)

    total_time_s = time.perf_counter() - t_start_total
    avg_fps = num_frames / total_time_s if total_time_s > 0 else 0.0
    median_latency = float(np.median(frame_latencies_ms))
    p95_latency = float(np.percentile(frame_latencies_ms, 95))
    avg_inf_ms = float(np.mean(inference_latencies_ms))

    # Memory / CPU diagnostics
    try:
        import psutil
        process = psutil.Process()
        ram_mb = process.memory_info().rss / (1024 * 1024)
        cpu_pct = psutil.cpu_percent(interval=None)
    except Exception:
        ram_mb = 0.0
        cpu_pct = 0.0

    result = {
        "model_weights": weights_path,
        "device": device,
        "resolution": [1280, 720],
        "total_frames_processed": num_frames,
        "elapsed_seconds": round(total_time_s, 2),
        "end_to_end_fps": round(avg_fps, 2),
        "median_latency_ms": round(median_latency, 2),
        "p95_latency_ms": round(p95_latency, 2),
        "mean_inference_time_ms": round(avg_inf_ms, 2),
        "ram_usage_mb": round(ram_mb, 1),
        "cpu_percent": cpu_pct,
    }

    logger.info("Results for %s:", weights_path)
    logger.info("  End-to-end FPS  : %.2f", avg_fps)
    logger.info("  Median Latency  : %.2f ms", median_latency)
    logger.info("  P95 Latency     : %.2f ms", p95_latency)
    logger.info("  Mean Inference  : %.2f ms", avg_inf_ms)
    logger.info("  RAM Usage       : %.1f MB", ram_mb)

    pipeline.shutdown()
    return result


def main():
    parser = argparse.ArgumentParser(description="Benchmark YOLO11 Traffic Pipeline")
    parser.add_argument("--frames", type=int, default=100, help="Number of benchmark frames")
    parser.add_argument("--device", type=str, default="cpu", help="Device (cpu, 0)")
    args = parser.parse_args()

    artifacts_dir = PROJECT_ROOT / "artifacts"
    artifacts_dir.mkdir(parents=True, exist_ok=True)

    results = {}

    # 1. Benchmark YOLO11s (Primary Baseline)
    weights_s = "models/yolo11s.pt"
    if (PROJECT_ROOT / weights_s).exists():
        results["yolo11s"] = benchmark_model(weights_s, num_frames=args.frames, device=args.device)

    # 2. Benchmark YOLO11n (Lightweight Alternative)
    weights_n = "models/yolo11n.pt"
    if (PROJECT_ROOT / weights_n).exists():
        results["yolo11n"] = benchmark_model(weights_n, num_frames=args.frames, device=args.device)

    out_file = artifacts_dir / "benchmark_report.json"
    out_file.write_text(json.dumps(results, indent=2), encoding="utf-8")
    logger.info("Full benchmark report saved -> %s", out_file)


if __name__ == "__main__":
    main()
