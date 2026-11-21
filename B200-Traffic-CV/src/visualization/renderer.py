"""
B200-Traffic-CV — Traffic Visualization & Demonstration Renderer

Renders vehicle detections, tracking IDs, trajectory trails, virtual counting lines,
calibrated speeds, live metrics panel, and an engineering algorithm explanation strip.

Requirements: Section 10, Step 9.
"""
from __future__ import annotations

import logging
from typing import Dict, List, Optional, Tuple

import cv2
import numpy as np

from src.counting.counter import CountingLine, CrossingEvent
from src.detection.detector import Detection
from src.speed.estimator import SpeedEstimate
from src.tracking.tracker import Track

logger = logging.getLogger(__name__)


class TrafficRenderer:
    """Renders overlays, metrics panels, and algorithm explanations on OpenCV frames."""

    # Color map in BGR for 4 B200 vehicle classes
    CLASS_COLORS_BGR: Dict[int, Tuple[int, int, int]] = {
        0: (255, 255, 0),    # motorcycle: Cyan (BGR: 255, 255, 0)
        1: (0, 255, 0),      # car: Green
        2: (0, 200, 255),    # van: Amber / Orange-Yellow
        3: (0, 0, 255),      # heavy_vehicle: Red
    }

    CLASS_ICONS: Dict[str, str] = {
        "motorcycle": "Motor",
        "car": "Mobil",
        "van": "Van",
        "heavy_vehicle": "Truk/Bus",
    }

    def __init__(self, panel_width: int = 320, algorithm_height: int = 70) -> None:
        self.panel_width = panel_width
        self.algorithm_height = algorithm_height

    def draw_detections(self, frame: np.ndarray, detections: List[Detection]) -> np.ndarray:
        """Draw bounding boxes and class labels with confidence on the frame."""
        for det in detections:
            x1, y1, x2, y2 = map(int, det.bbox_xyxy)
            color = self.CLASS_COLORS_BGR.get(det.class_id, (200, 200, 200))

            cv2.rectangle(frame, (x1, y1), (x2, y2), color, 2)
            label = f"{det.class_name} {det.confidence:.2f}"
            t_size, _ = cv2.getTextSize(label, cv2.FONT_HERSHEY_SIMPLEX, 0.45, 1)

            # Label banner
            cv2.rectangle(frame, (x1, max(0, y1 - 18)), (x1 + t_size[0] + 4, y1), color, -1)
            cv2.putText(frame, label, (x1 + 2, y1 - 4), cv2.FONT_HERSHEY_SIMPLEX, 0.45, (0, 0, 0), 1, cv2.LINE_AA)
        return frame

    def draw_tracks(
        self,
        frame: np.ndarray,
        tracks: List[Track],
        speed_estimates: Optional[Dict[int, SpeedEstimate]] = None,
    ) -> np.ndarray:
        """Draw tracked bounding boxes, persistent IDs, ground anchors, trajectories and speeds."""
        speeds = speed_estimates or {}
        for trk in tracks:
            x1, y1, x2, y2 = map(int, trk.bbox_xyxy)
            color = self.CLASS_COLORS_BGR.get(trk.class_id, (0, 255, 255))

            # Bounding box
            cv2.rectangle(frame, (x1, y1), (x2, y2), color, 2)

            # Track ID banner
            speed_info = speeds.get(trk.track_id)
            if speed_info and speed_info.valid and speed_info.speed_kmh is not None:
                speed_str = f" {speed_info.speed_kmh:.1f} km/h"
                speed_color = (0, 255, 0)
            else:
                speed_str = " --- km/h"
                speed_color = (180, 180, 180)

            label = f"#{trk.track_id} {trk.class_name}{speed_str}"
            t_size, _ = cv2.getTextSize(label, cv2.FONT_HERSHEY_SIMPLEX, 0.45, 1)

            cv2.rectangle(frame, (x1, max(0, y1 - 20)), (x1 + t_size[0] + 6, y1), (30, 30, 30), -1)
            cv2.rectangle(frame, (x1, max(0, y1 - 20)), (x1 + t_size[0] + 6, y1), color, 1)
            cv2.putText(frame, label, (x1 + 3, y1 - 5), cv2.FONT_HERSHEY_SIMPLEX, 0.45, (255, 255, 255), 1, cv2.LINE_AA)

            # Draw trajectory trail (ground anchor points)
            if len(trk.trajectory) > 1:
                pts = np.array(trk.trajectory[-20:], dtype=np.int32).reshape((-1, 1, 2))
                cv2.polylines(frame, [pts], isClosed=False, color=color, thickness=2, lineType=cv2.LINE_AA)

            # Draw ground anchor dot
            gx, gy = map(int, trk.ground_anchor)
            cv2.circle(frame, (gx, gy), 4, (0, 0, 255), -1)

        return frame

    def draw_counting_lines(self, frame: np.ndarray, lines: List[CountingLine]) -> np.ndarray:
        """Draw virtual counting lines across the camera view with direction indicator."""
        h, w = frame.shape[:2]
        for line in lines:
            x1, y1 = int(line.start_norm[0] * w), int(line.start_norm[1] * h)
            x2, y2 = int(line.end_norm[0] * w), int(line.end_norm[1] * h)

            # Draw counting line
            cv2.line(frame, (x1, y1), (x2, y2), (0, 255, 255), 2, cv2.LINE_AA)

            # Line label
            mid_x, mid_y = (x1 + x2) // 2, (y1 + y2) // 2
            label = f"Garis Hitung: {line.name} ({line.direction})"
            cv2.putText(frame, label, (mid_x - 60, mid_y - 8), cv2.FONT_HERSHEY_SIMPLEX, 0.45, (0, 255, 255), 1, cv2.LINE_AA)

            # Direction arrow
            if line.direction == "top_to_bottom":
                cv2.arrowedLine(frame, (mid_x, mid_y - 15), (mid_x, mid_y + 15), (0, 255, 255), 2, tipLength=0.4)
            elif line.direction == "bottom_to_top":
                cv2.arrowedLine(frame, (mid_x, mid_y + 15), (mid_x, mid_y - 15), (0, 255, 255), 2, tipLength=0.4)

        return frame

    def draw_metrics_panel(
        self,
        frame: np.ndarray,
        metrics: dict,
    ) -> np.ndarray:
        """
        Draw transparent right-hand metrics sidebar showing counts, speeds, and performance.
        """
        h, w = frame.shape[:2]
        px = w - self.panel_width

        # Semi-transparent dark background for panel
        overlay = frame.copy()
        cv2.rectangle(overlay, (px, 0), (w, h), (15, 15, 20), -1)
        cv2.addWeighted(overlay, 0.85, frame, 0.15, 0, frame)

        # Panel separator line
        cv2.line(frame, (px, 0), (px, h), (70, 70, 80), 1)

        y = 25
        dy = 22

        def write_text(txt: str, color=(255, 255, 255), scale=0.45, bold=False):
            nonlocal y
            thick = 2 if bold else 1
            cv2.putText(frame, txt, (px + 14, y), cv2.FONT_HERSHEY_SIMPLEX, scale, color, thick, cv2.LINE_AA)
            y += dy

        write_text("SISTEM TRAFIK B200", color=(0, 215, 255), scale=0.55, bold=True)
        write_text("Monitoring Kebisingan & Lalu Lintas", color=(180, 180, 180), scale=0.38)
        y += 6

        # Hardware & Model Info
        model_name = metrics.get("model", "YOLO11s")
        device_str = metrics.get("device", "CPU")
        write_text(f"Model       : {model_name} ({device_str})")
        write_text(f"Input Res   : {w}x{h} RGB8")
        write_text(f"Input FPS   : {metrics.get('source_fps', 30.0):.1f} FPS")
        proc_fps = metrics.get("proc_fps", 0.0)
        fps_color = (0, 255, 0) if proc_fps >= 30.0 else (0, 165, 255)
        write_text(f"Proses FPS  : {proc_fps:.1f} FPS", color=fps_color, bold=True)
        write_text(f"Inferensi   : {metrics.get('inference_ms', 0.0):.1f} ms")
        y += 6

        # Calibration status
        cal_status = metrics.get("calibration_status", "TIDAK ADA")
        cal_color = (0, 255, 0) if cal_status == "OK" else (0, 165, 255)
        write_text(f"Kalibrasi   : {cal_status}", color=cal_color, bold=True)
        y += 8

        # Vehicle Counts
        write_text("-- JUMLAH KENDARAAN --", color=(0, 215, 255), bold=True)
        counts = metrics.get("counts", {})
        write_text(f"  Motorcycle  : {counts.get('motorcycle', 0)}", color=self.CLASS_COLORS_BGR[0])
        write_text(f"  Car (Mobil) : {counts.get('car', 0)}", color=self.CLASS_COLORS_BGR[1])
        write_text(f"  Van         : {counts.get('van', 0)}", color=self.CLASS_COLORS_BGR[2])
        write_text(f"  Heavy Veh.  : {counts.get('heavy_vehicle', 0)}", color=self.CLASS_COLORS_BGR[3])
        total = sum(counts.values()) if counts else 0
        write_text(f"  TOTAL       : {total} kendaraan", color=(255, 255, 255), bold=True)
        y += 8

        # Speed Stats
        write_text("-- ESTIMASI KECEPATAN --", color=(0, 215, 255), bold=True)
        avg_spd = metrics.get("avg_speed_kmh")
        spd_str = f"{avg_spd:.1f} km/h" if avg_spd is not None else "--- km/h (Menunggu)"
        write_text(f"  Rata-rata   : {spd_str}")
        write_text(f"  Sampel Valid: {metrics.get('valid_speed_samples', 0)}")
        y += 8

        # 60s Interval Aggregation
        write_text("-- AGREGASI 60 DETIK --", color=(0, 215, 255), bold=True)
        write_text(f"  Interval ID : {metrics.get('interval_id', 0)}")
        write_text(f"  Elapsed     : {metrics.get('elapsed_seconds', 0.0):.0f} s")
        laeq = metrics.get("laeq_dba")
        laeq_str = f"{laeq:.1f} dBA" if laeq is not None else "--- dBA"
        write_text(f"  LAeq (60s)  : {laeq_str}", color=(255, 200, 100))

        return frame

    def draw_algorithm_panel(self, frame: np.ndarray, current_stage: str = "Inference") -> np.ndarray:
        """
        Draw bottom pipeline flowchart explaining the algorithm sequence to supervisors.
        Sequence: Frame → YOLO11 → ByteTrack → Counting → Speed → Aggregasi
        """
        h, w = frame.shape[:2]
        strip_y = h - self.algorithm_height

        # Semi-transparent strip
        overlay = frame.copy()
        cv2.rectangle(overlay, (0, strip_y), (w, h), (20, 20, 25), -1)
        cv2.addWeighted(overlay, 0.90, frame, 0.10, 0, frame)
        cv2.line(frame, (0, strip_y), (w, strip_y), (80, 80, 90), 1)

        stages = [
            ("1. Akuisisi", "Frame 1280x720 RGB8"),
            ("2. YOLO11s", "Deteksi 4 Kelas B200"),
            ("3. ByteTrack", "Pelacakan Multi-Objek"),
            ("4. Counting", "Garis Virtual Crossing"),
            ("5. Kecepatan", "Homografi Ground-Plane"),
            ("6. Agregasi", "Record JSON 60 Detik"),
        ]

        stage_width = w // len(stages)
        for i, (title, subtitle) in enumerate(stages):
            sx = i * stage_width
            is_active = (current_stage.lower() in title.lower())

            # Active stage highlight
            if is_active:
                cv2.rectangle(frame, (sx + 4, strip_y + 4), (sx + stage_width - 4, h - 4), (0, 100, 150), -1)
                cv2.rectangle(frame, (sx + 4, strip_y + 4), (sx + stage_width - 4, h - 4), (0, 215, 255), 1)
                title_color = (0, 255, 255)
            else:
                title_color = (220, 220, 220)

            # Text
            cv2.putText(frame, title, (sx + 10, strip_y + 26), cv2.FONT_HERSHEY_SIMPLEX, 0.42, title_color, 1, cv2.LINE_AA)
            cv2.putText(frame, subtitle, (sx + 10, strip_y + 50), cv2.FONT_HERSHEY_SIMPLEX, 0.35, (160, 160, 160), 1, cv2.LINE_AA)

            # Arrow between stages
            if i < len(stages) - 1:
                ax = sx + stage_width - 8
                cv2.putText(frame, ">", (ax, strip_y + 38), cv2.FONT_HERSHEY_SIMPLEX, 0.5, (100, 100, 110), 1, cv2.LINE_AA)

        return frame

    def render_full_frame(
        self,
        frame: np.ndarray,
        detections: List[Detection],
        tracks: List[Track],
        counting_lines: List[CountingLine],
        speed_estimates: Dict[int, SpeedEstimate],
        metrics: dict,
        current_stage: str = "Inference",
    ) -> np.ndarray:
        """Render complete demonstration visualization on the frame."""
        # Convert RGB to BGR for OpenCV display
        display_frame = cv2.cvtColor(frame, cv2.COLOR_RGB2BGR)

        self.draw_counting_lines(display_frame, counting_lines)
        if tracks:
            self.draw_tracks(display_frame, tracks, speed_estimates)
        else:
            self.draw_detections(display_frame, detections)

        self.draw_metrics_panel(display_frame, metrics)
        self.draw_algorithm_panel(display_frame, current_stage)
        return display_frame
