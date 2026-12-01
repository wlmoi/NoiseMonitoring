"""
B200-Traffic-CV — Vehicle Detector
YOLO11s-based detector with four-class mapping and inference timing.

Requirements: CV-01, CV-02, Step 2.
"""
from __future__ import annotations

import logging
import os
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Union

import numpy as np

logger = logging.getLogger(__name__)


@dataclass
class Detection:
    """Single vehicle detection result."""
    bbox_xyxy: np.ndarray  # [x1, y1, x2, y2] in pixel coords
    class_id: int
    class_name: str
    confidence: float
    frame_id: int = 0
    timestamp: float = 0.0


class VehicleDetector:
    """
    Ultralytics YOLO11s vehicle detector.

    Supports exactly four B200 vehicle classes:
        0: motorcycle
        1: car
        2: van
        3: heavy_vehicle
    """

    CLASS_NAMES: Dict[int, str] = {
        0: "motorcycle",
        1: "car",
        2: "van",
        3: "heavy_vehicle",
    }

    # Standard COCO to B200 vehicle class remapping (for pretrained yolo11s.pt)
    # COCO classes: 2=car, 3=motorcycle, 5=bus, 7=truck
    COCO_TO_B200: Dict[int, int] = {
        3: 0,  # motorcycle -> motorcycle
        2: 1,  # car -> car
        5: 3,  # bus -> heavy_vehicle
        7: 3,  # truck -> heavy_vehicle
    }

    def __init__(
        self,
        weights_path: Union[str, Path] = "models/yolo11s.pt",
        device: str = "cpu",
        conf_threshold: float = 0.35,
        iou_threshold: float = 0.45,
        input_size: tuple[int, int] = (1280, 720),
        remap_coco: Optional[bool] = None,
    ) -> None:
        self.weights_path = Path(weights_path)
        self.device = device
        self.conf_threshold = conf_threshold
        self.iou_threshold = iou_threshold
        self.input_size = input_size
        self.remap_coco = remap_coco
        self.latest_inference_time_ms: float = 0.0
        self._model = None
        self._is_coco_model = False
        self.model_schema = "unknown"
        self.model_status = "not_loaded"
        self.model_warning = ""

    def load(self) -> None:
        """Load YOLO11 model weights with safe environment configuration."""
        # Ensure config directories exist before importing ultralytics
        project_root = Path(__file__).resolve().parent.parent.parent
        os.environ.setdefault("YOLO_CONFIG_DIR", str(project_root / ".ultralytics"))
        os.environ.setdefault("MPLCONFIGDIR", str(project_root / ".matplotlib"))

        try:
            from ultralytics import YOLO
            # Search for model weights if not at specified exact path
            candidate_paths = [
                self.weights_path,
                project_root / self.weights_path,
                project_root / "models" / self.weights_path.name,
                project_root / self.weights_path.name,
            ]
            actual_path = None
            for p in candidate_paths:
                if Path(p).exists():
                    actual_path = Path(p)
                    break

            if actual_path is None:
                raise FileNotFoundError(f"Model weights not found at candidate paths: {candidate_paths}")

            import torch
            if self.device != "cpu" and not torch.cuda.is_available():
                logger.warning("CUDA requested (%s) but not available in current PyTorch build. Falling back to CPU.", self.device)
                self.device = "cpu"

            logger.info("Loading YOLO model from %s on device=%s", actual_path, self.device)
            self._model = YOLO(str(actual_path))

            names = getattr(self._model, "names", None)
            if not isinstance(names, dict):
                raise RuntimeError(
                    f"Checkpoint {actual_path} does not expose a usable class-name mapping."
                )

            b200_names = {i: name for i, name in self.CLASS_NAMES.items()}
            four_class_b200 = (
                len(names) == 4
                and all(names.get(i) == b200_names[i] for i in range(4))
            )
            coco_names = (
                len(names) == 80
                and names.get(2) == "car"
                and names.get(3) == "motorcycle"
                and names.get(5) == "bus"
                and names.get(7) == "truck"
            )

            if four_class_b200:
                self._is_coco_model = False
                self.model_schema = "b200"
                self.model_status = "verified"
                self.model_warning = ""
            elif coco_names:
                if self.remap_coco is False:
                    raise RuntimeError(
                        f"Checkpoint {actual_path} is standard COCO; COCO remapping was explicitly disabled."
                    )
                self._is_coco_model = True
                self.model_schema = "coco"
                self.model_status = "verified_coco"
                self.model_warning = (
                    "COCO weights support motorcycle, car, and heavy_vehicle (bus/truck); "
                    "a separate van class is unsupported."
                )
            else:
                raise RuntimeError(
                    f"Unsupported checkpoint schema for {actual_path}: "
                    "expected verified B200 names {motorcycle, car, van, heavy_vehicle} "
                    "or standard 80-class COCO names. "
                    "Provide an explicit mapping or a fine-tuned 4-class B200 checkpoint."
                )

            # Run warm-up inference on a dummy frame
            dummy_img = np.zeros((self.input_size[1], self.input_size[0], 3), dtype=np.uint8)
            _ = self._model(dummy_img, device=self.device, verbose=False)
            logger.info("YOLO model loaded and warmed up successfully (COCO remapping=%s)", self._is_coco_model)
        except Exception as exc:
            raise RuntimeError(f"Failed to load YOLO model from {self.weights_path}: {exc}") from exc

    @property
    def raw_model(self):
        """Access underlying Ultralytics YOLO model instance."""
        return self._model

    def detect(
        self,
        frame: np.ndarray,
        frame_id: int = 0,
        timestamp: float = 0.0,
        conf_threshold: Optional[float] = None,
    ) -> List[Detection]:
        """
        Run inference on an RGB frame and return detected B200 vehicles.

        Parameters
        ----------
        frame:
            RGB image as numpy array (H, W, 3).
        frame_id:
            Sequential frame index.
        timestamp:
            Capture timestamp (seconds).
        conf_threshold:
            Optional override for confidence threshold.
        """
        if self._model is None:
            self.load()

        conf = conf_threshold if conf_threshold is not None else self.conf_threshold

        t0 = time.perf_counter()
        try:
            results = self._model(
                frame,
                device=self.device,
                conf=conf,
                iou=self.iou_threshold,
                verbose=False,
            )
        except Exception as exc:
            logger.error("Inference failed on frame_id=%d: %s", frame_id, exc)
            return []

        self.latest_inference_time_ms = (time.perf_counter() - t0) * 1000.0

        detections: List[Detection] = []
        for result in results:
            boxes = result.boxes
            if boxes is None or len(boxes) == 0:
                continue

            for i in range(len(boxes)):
                raw_cls = int(boxes.cls[i].item())
                confidence = float(boxes.conf[i].item())
                xyxy = boxes.xyxy[i].cpu().numpy().astype(np.float32)

                if self._is_coco_model:
                    # Filter and remap COCO vehicle classes
                    if raw_cls not in self.COCO_TO_B200:
                        continue
                    b200_cls = self.COCO_TO_B200[raw_cls]
                else:
                    # Model already trained on 4 B200 classes
                    if raw_cls not in self.CLASS_NAMES:
                        continue
                    b200_cls = raw_cls

                class_name = self.CLASS_NAMES[b200_cls]
                detections.append(
                    Detection(
                        bbox_xyxy=xyxy,
                        class_id=b200_cls,
                        class_name=class_name,
                        confidence=confidence,
                        frame_id=frame_id,
                        timestamp=timestamp,
                    )
                )

        return detections
