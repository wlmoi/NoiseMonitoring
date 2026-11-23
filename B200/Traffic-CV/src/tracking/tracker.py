"""
VehicleTracker: ByteTrack-based multi-object tracker.

Wraps the ultralytics tracking API (bytetrack.yaml) and adds:
- persistent Track state across frames
- class voting via confidence-weighted history
- trajectory accumulation
"""

from __future__ import annotations

import logging
import time
from collections import defaultdict, deque
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

import numpy as np

from src.detection.detector import Detection

logger = logging.getLogger(__name__)

CLASS_NAMES: Dict[int, str] = {
    0: "motorcycle",
    1: "car",
    2: "van",
    3: "heavy_vehicle",
}


@dataclass
class Track:
    """Represents one tracked vehicle at a single point in time."""

    track_id: int
    class_id: int
    class_name: str
    bbox_xyxy: np.ndarray           # shape (4,) pixel coords
    ground_anchor: Tuple[float, float]  # bottom-centre in pixels
    timestamp: float                # time.monotonic()
    tracking_state: str             # "tracked" | "lost" | "new"
    trajectory: List[Tuple[float, float]]   # ground_anchor history (pixels)
    class_history: List[Tuple[int, float]]  # (class_id, confidence) pairs


class VehicleTracker:
    """
    Multi-object vehicle tracker built on ultralytics' ByteTrack integration.

    Parameters
    ----------
    tracker_config_path:
        Path to ``bytetrack.yaml`` config consumed by ultralytics.
    min_observations:
        Minimum number of class observations before the voted class is
        considered finalised.  Tracks with fewer observations retain the
        raw detector class.
    history_length:
        Maximum number of (class_id, confidence) pairs retained per track.
    """

    def __init__(
        self,
        tracker_config_path: str = "configs/tracker.yaml",
        min_observations: int = 3,
        history_length: int = 30,
        inference_size: int = 640,
    ) -> None:
        from pathlib import Path
        p = Path(tracker_config_path)
        if not p.is_absolute():
            project_root = Path(__file__).resolve().parent.parent.parent
            if (project_root / p).exists():
                p = project_root / p
            elif (project_root / "configs" / "tracker.yaml").exists():
                p = project_root / "configs" / "tracker.yaml"
        self._tracker_config_path = str(p)
        self._min_observations = min_observations
        self._history_length = history_length
        self._inference_size = inference_size

        # Persistent track state keyed by track_id
        self._trajectories: Dict[int, deque] = defaultdict(
            lambda: deque(maxlen=history_length)
        )
        self._class_histories: Dict[int, deque] = defaultdict(
            lambda: deque(maxlen=history_length)
        )

        # ultralytics model reference — shared from detector or standalone
        self._model = None

    COCO_TO_B200: Dict[int, int] = {
        3: 0,  # motorcycle -> motorcycle
        2: 1,  # car -> car
        5: 3,  # bus -> heavy_vehicle
        7: 3,  # truck -> heavy_vehicle
    }

    def _is_coco_model(self) -> bool:
        """Check if injected model has 80 classes (standard COCO weights)."""
        if self._model is not None and hasattr(self._model, "names") and isinstance(self._model.names, dict):
            return len(self._model.names) == 80
        return True

    def _remap_class(self, raw_cls: int) -> Optional[int]:
        """Remap model class to B200 4 classes (0: motor, 1: car, 2: van, 3: heavy)."""
        if self._is_coco_model():
            return self.COCO_TO_B200.get(raw_cls)
        # Custom 4-class model
        if raw_cls in CLASS_NAMES:
            return raw_cls
        return None

    def set_model(self, model: object) -> None:
        """
        Inject the already-loaded ultralytics YOLO model so its built-in
        tracker can be used without loading a second set of weights.
        """
        self._model = model
        logger.info("Tracker model reference set")

    live_options: Optional[dict] = None

    def set_inference_size(self, inference_size: int) -> None:
        """Set the Ultralytics tracking inference resolution."""
        self._inference_size = max(320, int(inference_size))

    # ------------------------------------------------------------------
    # Class voting
    # ------------------------------------------------------------------

    def _vote_class(
        self,
        track_id: int,
        class_id: int,
        confidence: float,
    ) -> Tuple[int, str]:
        """
        Update class history for *track_id* and return the voted class.

        Uses confidence-weighted voting: each (class_id, confidence) pair
        contributes its confidence to that class bucket.  The class with the
        highest total confidence wins.
        """
        self._class_histories[track_id].append((class_id, confidence))
        history = self._class_histories[track_id]

        if len(history) < self._min_observations:
            # Not enough history — use raw detector class
            return class_id, CLASS_NAMES.get(class_id, "unknown")

        # Aggregate confidence per class
        class_scores: Dict[int, float] = defaultdict(float)
        for cid, conf in history:
            class_scores[cid] += conf

        voted_class_id = max(class_scores, key=lambda k: class_scores[k])
        return voted_class_id, CLASS_NAMES.get(voted_class_id, "unknown")

    # ------------------------------------------------------------------
    # Ground anchor
    # ------------------------------------------------------------------

    @staticmethod
    def _ground_anchor(bbox_xyxy: np.ndarray) -> Tuple[float, float]:
        """Return the bottom-centre of a bounding box."""
        x1, y1, x2, y2 = float(bbox_xyxy[0]), float(bbox_xyxy[1]), float(bbox_xyxy[2]), float(bbox_xyxy[3])
        cx = (x1 + x2) / 2.0
        return cx, y2

    # ------------------------------------------------------------------
    # Core update
    # ------------------------------------------------------------------

    def update(
        self,
        detections: List[Detection],
        frame: np.ndarray,
        frame_id: int,
    ) -> List[Track]:
        """
        Run ByteTrack on the current frame's detections.

        Parameters
        ----------
        detections:
            Output of VehicleDetector.detect() for this frame.
        frame:
            The RGB frame (H×W×3) used by ultralytics for tracker internals.
        frame_id:
            Sequential frame counter for logging.

        Returns
        -------
        List[Track]
            One Track per active tracked vehicle.  Returns empty list on
            any error.
        """
        if self._model is None:
            logger.error("Tracker model not set — call set_model() first")
            return []

        try:
            results = self._model.track(
                frame,
                tracker=self._tracker_config_path,
                persist=True,
                verbose=False,
                imgsz=self._inference_size,
                **(self.live_options or {}),
            )
        except Exception as exc:
            if self.live_options is not None:
                raise
            logger.error("Tracker update error (frame_id=%d): %s", frame_id, exc, exc_info=True)
            return []

        tracks: List[Track] = []
        ts = time.monotonic()

        try:
            for result in results:
                if result.boxes is None or result.boxes.id is None:
                    continue
                boxes = result.boxes
                for i in range(len(boxes)):
                    if boxes.id is None:
                        continue
                    tid = int(boxes.id[i].item())
                    raw_cls_id = int(boxes.cls[i].item())
                    conf = float(boxes.conf[i].item())
                    bbox = boxes.xyxy[i].cpu().numpy().astype(np.float32)

                    b200_cls = self._remap_class(raw_cls_id)
                    if b200_cls is None:
                        # Non-vehicle object detected by COCO (e.g. person, traffic light)
                        continue

                    voted_cls_id, voted_cls_name = self._vote_class(tid, b200_cls, conf)
                    anchor = self._ground_anchor(bbox)

                    # Update trajectory
                    self._trajectories[tid].append(anchor)
                    traj_snapshot = list(self._trajectories[tid])
                    hist_snapshot = list(self._class_histories[tid])

                    state = "tracked"
                    track = Track(
                        track_id=tid,
                        class_id=voted_cls_id,
                        class_name=voted_cls_name,
                        bbox_xyxy=bbox,
                        ground_anchor=anchor,
                        timestamp=ts,
                        tracking_state=state,
                        trajectory=traj_snapshot,
                        class_history=hist_snapshot,
                    )
                    tracks.append(track)
        except Exception as exc:
            if self.live_options is not None:
                raise
            logger.error("Track extraction error: %s", exc, exc_info=True)

        logger.debug("frame_id=%d active_tracks=%d", frame_id, len(tracks))
        return tracks

    # ------------------------------------------------------------------
    # Maintenance
    # ------------------------------------------------------------------

    def reset(self) -> None:
        """
        Clear all persistent tracker state.

        Use only when switching to a completely different video stream.
        Do NOT call per frame.
        """
        self._trajectories.clear()
        self._class_histories.clear()
        if self._model is not None:
            try:
                # Reset ultralytics tracker internals
                self._model.predictor = None
            except Exception:
                pass
        logger.info("Tracker state reset")

    def prune_stale_tracks(self, active_track_ids: set[int]) -> None:
        """Remove trajectory/history entries for tracks no longer active."""
        stale = set(self._trajectories.keys()) - active_track_ids
        for tid in stale:
            self._trajectories.pop(tid, None)
            self._class_histories.pop(tid, None)
        if stale:
            logger.debug("Pruned %d stale track entries", len(stale))
