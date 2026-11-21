"""
B200-Traffic-CV — Camera Calibration Module

Transforms perspective image coordinates (pixels) to real-world ground-plane
coordinates (meters) via planar homography.

Requirement: CV-07, CV-08, Step 5.
"""
from __future__ import annotations

import logging
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple, Union

import cv2
import numpy as np
import yaml

logger = logging.getLogger(__name__)


@dataclass
class CalibrationData:
    """Stores camera calibration geometry and transformation matrices."""
    status: str  # "uncalibrated" | "calibrated" | "invalid"
    resolution: Tuple[int, int] = (1280, 720)  # (width, height)
    homography_matrix: Optional[np.ndarray] = None
    inverse_homography: Optional[np.ndarray] = None
    reference_points_image: List[Tuple[float, float]] = field(default_factory=list)
    reference_points_world: List[Tuple[float, float]] = field(default_factory=list)
    valid_region: Optional[np.ndarray] = None  # Polygon of valid ground region in pixels
    calibration_error_px: Optional[float] = None
    metadata: Dict[str, str] = field(default_factory=dict)

    def is_valid(self) -> bool:
        """Return True if homography matrix is present and status is 'calibrated'."""
        return self.status == "calibrated" and self.homography_matrix is not None


class Calibrator:
    """Manages geometric calibration between image plane and real-world ground plane."""

    def __init__(self, calibration_data: Optional[CalibrationData] = None) -> None:
        self.data = calibration_data or CalibrationData(status="uncalibrated")

    @classmethod
    def load_from_yaml(cls, path: Union[str, Path]) -> "Calibrator":
        """Load calibration parameters from a YAML file."""
        file_path = Path(path)
        if not file_path.exists():
            logger.warning("Calibration file not found at %s. Initializing uncalibrated.", path)
            return cls(CalibrationData(status="uncalibrated"))

        try:
            with open(file_path, "r", encoding="utf-8") as f:
                cfg = yaml.safe_load(f)

            calib_cfg = cfg.get("calibration", {})
            status = calib_cfg.get("status", "uncalibrated")
            if status != "calibrated":
                return cls(CalibrationData(status="uncalibrated"))

            res = tuple(calib_cfg.get("resolution", [1280, 720]))
            h_raw = calib_cfg.get("homography_matrix")
            h_matrix = np.array(h_raw, dtype=np.float64) if h_raw is not None else None
            inv_h = np.linalg.inv(h_matrix) if h_matrix is not None else None

            ref_pts = calib_cfg.get("reference_points", [])
            img_pts = [tuple(p["image"]) for p in ref_pts if "image" in p]
            world_pts = [tuple(p["world"]) for p in ref_pts if "world" in p]

            valid_reg_raw = calib_cfg.get("valid_region")
            valid_region = np.array(valid_reg_raw, dtype=np.int32) if valid_reg_raw else None
            err_px = calib_cfg.get("calibration_error_px")

            cal_data = CalibrationData(
                status=status,
                resolution=res,
                homography_matrix=h_matrix,
                inverse_homography=inv_h,
                reference_points_image=img_pts,
                reference_points_world=world_pts,
                valid_region=valid_region,
                calibration_error_px=float(err_px) if err_px is not None else None,
                metadata=calib_cfg.get("metadata", {}),
            )
            logger.info("Loaded calibration successfully: %s", path)
            return cls(cal_data)
        except Exception as exc:
            logger.error("Failed to parse calibration YAML from %s: %s", path, exc)
            return cls(CalibrationData(status="invalid"))

    def save_to_yaml(self, path: Union[str, Path]) -> None:
        """Save current calibration to a YAML configuration file."""
        file_path = Path(path)
        file_path.parent.mkdir(parents=True, exist_ok=True)

        ref_points = [
            {"image": list(img_p), "world": list(wld_p)}
            for img_p, wld_p in zip(self.data.reference_points_image, self.data.reference_points_world)
        ]

        h_list = self.data.homography_matrix.tolist() if self.data.homography_matrix is not None else None
        valid_reg_list = self.data.valid_region.tolist() if self.data.valid_region is not None else None

        data_dict = {
            "calibration": {
                "status": self.data.status,
                "resolution": list(self.data.resolution),
                "homography_matrix": h_list,
                "calibration_error_px": self.data.calibration_error_px,
                "reference_points": ref_points,
                "valid_region": valid_reg_list,
                "metadata": self.data.metadata,
            }
        }
        with open(file_path, "w", encoding="utf-8") as f:
            yaml.dump(data_dict, f, default_flow_style=False, sort_keys=False)
        logger.info("Saved calibration to %s", path)

    @classmethod
    def compute_homography(
        cls,
        image_points: List[Tuple[float, float]],
        world_points: List[Tuple[float, float]],
        resolution: Tuple[int, int] = (1280, 720),
    ) -> "Calibrator":
        """Compute planar homography from paired image and world coordinates."""
        if len(image_points) < 4 or len(world_points) < 4:
            raise ValueError(f"At least 4 paired points required, got {len(image_points)} and {len(world_points)}")
        if len(image_points) != len(world_points):
            raise ValueError("Number of image points must match number of world points")

        src_pts = np.array(image_points, dtype=np.float32)
        dst_pts = np.array(world_points, dtype=np.float32)

        H, mask = cv2.findHomography(src_pts, dst_pts, cv2.RANSAC, 5.0)
        if H is None:
            raise RuntimeError("Homography computation failed (matrix is singular or degenerate)")

        # Compute reprojection error in pixel coordinates
        inv_H = np.linalg.inv(H)
        world_homo = np.hstack([dst_pts, np.ones((len(dst_pts), 1), dtype=np.float32)])
        reprojected_homo = (inv_H @ world_homo.T).T
        reprojected_px = reprojected_homo[:, :2] / reprojected_homo[:, 2:3]
        errors = np.linalg.norm(src_pts - reprojected_px, axis=1)
        mean_error_px = float(np.mean(errors))

        # Default valid region as convex hull of input points
        hull_idx = cv2.convexHull(src_pts.astype(np.int32), returnPoints=True)
        valid_region = hull_idx.reshape(-1, 2)

        cal_data = CalibrationData(
            status="calibrated",
            resolution=resolution,
            homography_matrix=H,
            inverse_homography=inv_H,
            reference_points_image=image_points,
            reference_points_world=world_points,
            valid_region=valid_region,
            calibration_error_px=mean_error_px,
            metadata={"computed_via": "OpenCV findHomography (RANSAC)"},
        )
        return cls(cal_data)

    def image_to_world(self, point_image: Tuple[float, float]) -> Optional[Tuple[float, float]]:
        """Project a 2D image pixel coordinate (x, y) to world plane (X, Y) in meters."""
        if not self.data.is_valid():
            return None

        pt = np.array([point_image[0], point_image[1], 1.0], dtype=np.float64)
        wld = self.data.homography_matrix @ pt
        if abs(wld[2]) < 1e-8:
            return None
        return float(wld[0] / wld[2]), float(wld[1] / wld[2])

    def world_to_image(self, point_world: Tuple[float, float]) -> Optional[Tuple[float, float]]:
        """Project a 2D world plane point (X, Y) in meters back to image pixel coordinate (x, y)."""
        if not self.data.is_valid() or self.data.inverse_homography is None:
            return None

        pt = np.array([point_world[0], point_world[1], 1.0], dtype=np.float64)
        img = self.data.inverse_homography @ pt
        if abs(img[2]) < 1e-8:
            return None
        return float(img[0] / img[2]), float(img[1] / img[2])

    def is_in_valid_region(self, point_image: Tuple[float, float]) -> bool:
        """Check if an image point is within the calibrated observation polygon."""
        if not self.data.is_valid():
            return False
        if self.data.valid_region is None:
            # If no explicit polygon, verify it's within resolution boundaries
            w, h = self.data.resolution
            return 0 <= point_image[0] <= w and 0 <= point_image[1] <= h

        # Point polygon test: positive or zero means inside or on edge
        res = cv2.pointPolygonTest(self.data.valid_region, (float(point_image[0]), float(point_image[1])), False)
        return res >= 0
