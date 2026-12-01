"""
B200-Traffic-CV — End-to-End Traffic Pipeline Orchestrator

Integrates VideoCapture, VehicleDetector (YOLO11s), VehicleTracker (ByteTrack),
VehicleCounter (Virtual Line Crossing), SpeedEstimator (Calibrated Homography),
TrafficAggregator (60s Records), and TrafficRenderer.
"""
from __future__ import annotations

import logging
import os
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Union

import cv2
import numpy as np
import yaml

from src.aggregation.aggregator import TrafficAggregator, TrafficRecord
from src.calibration.calibrator import Calibrator
from src.capture.video_capture import FramePacket, VideoCapture
from src.counting.counter import CrossingEvent, VehicleCounter
from src.detection.detector import Detection, VehicleDetector
from src.evaluation.metrics import PerformanceBenchmark
from src.integration.mqtt_publisher import MQTTPublisher
from src.speed.estimator import SpeedEstimate, SpeedEstimator
from src.tracking.tracker import Track, VehicleTracker
from src.visualization.renderer import TrafficRenderer

logger = logging.getLogger(__name__)


@dataclass
class PipelineResult:
    """Outcome of processing a single frame through the complete CV pipeline."""
    frame_id: int
    timestamp: float
    detections: List[Detection]
    tracks: List[Track]
    crossing_events: List[CrossingEvent]
    speed_estimates: Dict[int, SpeedEstimate]
    cumulative_counts: Dict[str, int]
    latest_record: Optional[TrafficRecord] = None
    processed_image: Optional[np.ndarray] = None


class TrafficPipeline:
    """
    Complete real-time traffic monitoring pipeline for B200 project.
    """

    def __init__(self, config_dir: Union[str, Path] = "configs", *, record_intervals: bool = True) -> None:
        p = Path(config_dir)
        if not p.is_absolute():
            project_root = Path(__file__).resolve().parent.parent
            if (project_root / p).exists():
                p = project_root / p
        self.config_dir = p
        self._record_intervals = record_intervals
        self.detector: Optional[VehicleDetector] = None
        self.tracker: Optional[VehicleTracker] = None
        self.counter: Optional[VehicleCounter] = None
        self.calibrator: Optional[Calibrator] = None
        self.speed_estimator: Optional[SpeedEstimator] = None
        self.aggregator: Optional[TrafficAggregator] = None
        self.mqtt_publisher: Optional[MQTTPublisher] = None
        self.renderer: Optional[TrafficRenderer] = None
        self.benchmark = PerformanceBenchmark()

        self._active_interval_id: int = -1
        self._interval_crossings: List[CrossingEvent] = []
        self._interval_speeds: List[SpeedEstimate] = []
        self._latest_record: Optional[TrafficRecord] = None
        self._initialized = False
        self.initialization_error: Optional[str] = None

    def initialize(
        self,
        weights_path: Optional[Union[str, Path]] = None,
        device: Optional[str] = None,
        conf_threshold: Optional[float] = None,
        iou_threshold: Optional[float] = None,
        input_size: Optional[tuple[int, int]] = None,
    ) -> bool:
        """Load configuration files and initialize all pipeline components."""
        self.initialization_error = None
        # Setup ultralytics and matplotlib environment variables
        project_root = Path(__file__).resolve().parent.parent
        os.environ.setdefault("YOLO_CONFIG_DIR", str(project_root / ".ultralytics"))
        os.environ.setdefault("MPLCONFIGDIR", str(project_root / ".matplotlib"))

        try:
            # 1. Model configuration
            model_cfg_path = self.config_dir / "model.yaml"
            weights_name = "models/yolo11s.pt"
            configured_device = "cpu"
            conf_thresh = 0.35
            iou_thresh = 0.45
            if model_cfg_path.exists():
                with open(model_cfg_path, "r", encoding="utf-8") as f:
                    m_cfg = yaml.safe_load(f).get("model", {})
                    weights_name = m_cfg.get("weights", weights_name)
                    configured_device = m_cfg.get("device", configured_device)
                    conf_thresh = float(m_cfg.get("confidence_threshold", conf_thresh))
                    iou_thresh = float(m_cfg.get("iou_threshold", iou_thresh))

            if weights_path is not None:
                weights_name = str(weights_path)
            if conf_threshold is not None:
                conf_thresh = conf_threshold
            if iou_threshold is not None:
                iou_thresh = iou_threshold
            if input_size is not None:
                input_size = input_size
            else:
                input_size = (1280, 720)

            self.detector = VehicleDetector(
                weights_path=weights_name,
                device=device if device is not None else configured_device,
                conf_threshold=conf_thresh,
                iou_threshold=iou_thresh,
                input_size=input_size,
            )
            self.detector.load()

            # 2. Tracker configuration
            tracker_cfg_path = self.config_dir / "tracker.yaml"
            self.tracker = VehicleTracker(tracker_config_path=str(tracker_cfg_path))
            self.tracker.set_inference_size(max(input_size))
            if self.detector.raw_model is not None:
                self.tracker.set_model(self.detector.raw_model)

            # 3. Counting configuration
            counting_cfg_path = self.config_dir / "counting.yaml"
            self.counter = VehicleCounter.load_config(str(counting_cfg_path))

            # 4. Calibration & Speed configuration
            calib_cfg_path = self.config_dir / "calibration.yaml"
            self.calibrator = Calibrator.load_from_yaml(str(calib_cfg_path))
            self.speed_estimator = SpeedEstimator(calibrator=self.calibrator)

            # 5. Aggregator & MQTT
            if self._record_intervals:
                self.aggregator = TrafficAggregator(node_id="NODE_01")
            self.mqtt_publisher = MQTTPublisher(enabled=False)

            # 6. Renderer
            self.renderer = TrafficRenderer()

            self._initialized = True
            logger.info("TrafficPipeline initialized successfully")
            return True
        except Exception as exc:
            self.initialization_error = str(exc)
            logger.error("Failed to initialize TrafficPipeline: %s", exc, exc_info=True)
            return False

    def process_frame(
        self,
        frame_packet: FramePacket,
        render_visualization: bool = False,
        laeq_60s_dba: Optional[float] = None,
    ) -> PipelineResult:
        """
        Process a single video frame through all pipeline stages.

        Stages:
            1. Preprocessing / Timing
            2. Detection (YOLO11s)
            3. Tracking (ByteTrack)
            4. Counting (Line crossing)
            5. Speed estimation (Homography)
            6. 60-second Interval Aggregation
            7. Visualization (optional)
        """
        if not self._initialized:
            raise RuntimeError("Pipeline not initialized. Call initialize() first.")

        t_start = time.perf_counter()
        fid = frame_packet.frame_id
        ts = frame_packet.capture_timestamp
        rgb_image = frame_packet.image

        # 1. Tracking performs the only YOLO inference pass for this frame.
        t0 = time.perf_counter()
        tracks = self.tracker.update([], rgb_image, frame_id=fid)
        t_track = (time.perf_counter() - t0) * 1000.0
        detections = [
            Detection(
                bbox_xyxy=trk.bbox_xyxy,
                class_id=trk.class_id,
                class_name=trk.class_name,
                confidence=1.0,
                frame_id=fid,
                timestamp=ts,
            )
            for trk in tracks
        ]
        self.detector.latest_inference_time_ms = t_track
        self.benchmark.record_frame_time("inference", t_track)
        self.benchmark.record_frame_time("tracking", t_track)

        # 3. Counting
        t0 = time.perf_counter()
        crossings = self.counter.process_tracks(tracks, rgb_image.shape, timestamp=ts)
        t_count = (time.perf_counter() - t0) * 1000.0
        self.benchmark.record_frame_time("counting", t_count)

        # 4. Speed estimation
        t0 = time.perf_counter()
        speeds: Dict[int, SpeedEstimate] = {}
        for trk in tracks:
            sp = self.speed_estimator.estimate_speed(trk, current_timestamp=ts)
            speeds[trk.track_id] = sp
        t_speed = (time.perf_counter() - t0) * 1000.0
        self.benchmark.record_frame_time("speed", t_speed)

        # 5. Interval aggregation
        new_record = None
        if self.aggregator is not None:
            current_interval_id = int(ts // 60)

            if self._active_interval_id == -1:
                self._active_interval_id = current_interval_id

            # Accumulate crossing events and valid speed samples for current interval
            if crossings:
                self._interval_crossings.extend(crossings)
            for sp in speeds.values():
                if sp.valid:
                    self._interval_speeds.append(sp)

            # Check for 60-second interval boundary transition
            if current_interval_id > self._active_interval_id:
                new_record = self.aggregator.aggregate(
                    interval_id=self._active_interval_id,
                    crossing_events=self._interval_crossings,
                    speed_estimates=self._interval_speeds,
                    laeq_60s_dba=laeq_60s_dba,
                    calibration_valid=self.calibrator.data.is_valid(),
                )
                self._latest_record = new_record
                self.aggregator.save_record(new_record)
                self.mqtt_publisher.publish(new_record)

                # Reset interval accumulation for next interval
                self._active_interval_id = current_interval_id
                self._interval_crossings = []
                self._interval_speeds = []

        # 6. Visualization
        processed_frame = None
        if render_visualization and self.renderer is not None:
            t0 = time.perf_counter()
            cal_status = "OK" if self.calibrator.data.is_valid() else "TIDAK ADA"
            fps_summary = self.benchmark.get_summary()
            metrics = {
                "model": "YOLO11s",
                "device": self.detector.device.upper(),
                "source_fps": 30.0,
                "proc_fps": fps_summary.avg_fps,
                "inference_ms": self.detector.latest_inference_time_ms,
                "calibration_status": cal_status,
                "counts": self.counter.get_cumulative_counts(),
                "avg_speed_kmh": self._get_current_avg_speed(speeds),
                "valid_speed_samples": sum(1 for s in speeds.values() if s.valid),
                "interval_id": self._active_interval_id,
                "elapsed_seconds": ts % 60.0,
                "laeq_dba": laeq_60s_dba,
            }
            processed_frame = self.renderer.render_full_frame(
                frame=rgb_image,
                detections=detections,
                tracks=tracks,
                counting_lines=self.counter._lines,
                speed_estimates=speeds,
                metrics=metrics,
                current_stage="Inference",
            )
            t_viz = (time.perf_counter() - t0) * 1000.0
            self.benchmark.record_frame_time("visualization", t_viz)

        t_e2e = (time.perf_counter() - t_start) * 1000.0
        self.benchmark.record_frame_time("end_to_end", t_e2e)

        return PipelineResult(
            frame_id=fid,
            timestamp=ts,
            detections=detections,
            tracks=tracks,
            crossing_events=crossings,
            speed_estimates=speeds,
            cumulative_counts=self.counter.get_cumulative_counts(),
            latest_record=new_record or self._latest_record,
            processed_image=processed_frame,
        )

    def _get_current_avg_speed(self, speeds: Dict[int, SpeedEstimate]) -> Optional[float]:
        """Compute rolling average speed of currently active tracks."""
        valid_speeds = [s.speed_kmh for s in speeds.values() if s.valid and s.speed_kmh is not None]
        if not valid_speeds:
            return None
        return float(round(sum(valid_speeds) / len(valid_speeds), 1))

    def shutdown(self) -> None:
        """Close connections and cleanup pipeline resources."""
        if self.mqtt_publisher is not None:
            self.mqtt_publisher.close()
            self.mqtt_publisher = None
        self._initialized = False
        logger.info("TrafficPipeline shutdown completed")

    def reset(self) -> None:
        """Reset all session-specific counters, tracks, speeds, and intervals."""
        if self.tracker is not None:
            self.tracker.reset()
        if self.counter is not None:
            self.counter.reset()
        if self.speed_estimator is not None:
            self.speed_estimator.reset()
        if hasattr(self, "benchmark"):
            self.benchmark.reset()
        self._active_interval_id = -1
        self._interval_crossings = []
        self._interval_speeds = []
        self._latest_record = None
