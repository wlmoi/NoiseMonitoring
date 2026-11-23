"""
B200-Traffic-CV — Vehicle Speed Estimator

Estimates real-world speed in km/h from tracked vehicle motion using calibrated
ground-plane geometry (homography).

Requirements: CV-07, CV-08, CV-09, Step 6.
"""
from __future__ import annotations

import logging
import math
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

import numpy as np

from src.calibration.calibrator import CalibrationData, Calibrator
from src.tracking.tracker import Track

logger = logging.getLogger(__name__)


@dataclass
class SpeedEstimate:
    """Estimated physical speed result for a single vehicle track."""
    track_id: int
    speed_kmh: Optional[float]  # None if invalid
    valid: bool
    reason: str  # "ok", "calibration_unavailable", "insufficient_duration", etc.
    num_samples: int = 0
    displacement_m: float = 0.0
    duration_s: float = 0.0
    trajectory_world: List[Tuple[float, float]] = field(default_factory=list)


class SpeedEstimator:
    """
    Estimates vehicle speeds using road geometry calibration.

    Parameters
    ----------
    calibrator:
        Calibrator instance containing valid homography matrix.
    min_track_length_m:
        Minimum displacement in meters required for valid estimation.
    min_duration_s:
        Minimum observation time in seconds required for valid estimation.
    min_speed_kmh:
        Lower bound of physically reasonable vehicle speed.
    max_speed_kmh:
        Upper bound of physically reasonable vehicle speed.
    smoothing_window:
        Odd integer window size for smoothing ground-plane positions.
    """

    def __init__(
        self,
        calibrator: Optional[Calibrator] = None,
        min_track_length_m: float = 2.0,
        min_duration_s: float = 0.4,
        min_speed_kmh: float = 1.0,
        max_speed_kmh: float = 150.0,
        smoothing_window: int = 5,
    ) -> None:
        self.calibrator = calibrator or Calibrator()
        self.min_track_length_m = min_track_length_m
        self.min_duration_s = min_duration_s
        self.min_speed_kmh = min_speed_kmh
        self.max_speed_kmh = max_speed_kmh
        self.smoothing_window = smoothing_window

        # Track timestamps history: track_id -> List[float]
        self._track_timestamps: Dict[int, List[float]] = {}
        # Cached latest valid speed estimate per track_id
        self._cached_speeds: Dict[int, SpeedEstimate] = {}

    def set_calibrator(self, calibrator: Calibrator) -> None:
        """Update active calibrator instance."""
        self.calibrator = calibrator

    def record_timestamp(self, track_id: int, timestamp: float) -> None:
        """Record timestamp for track observation."""
        if track_id not in self._track_timestamps:
            self._track_timestamps[track_id] = []
        self._track_timestamps[track_id].append(timestamp)

    def estimate_speed(self, track: Track, current_timestamp: Optional[float] = None) -> SpeedEstimate:
        """
        Estimate speed in km/h for the given vehicle track.

        Parameters
        ----------
        track:
            Active Track object containing pixel trajectory.
        current_timestamp:
            Optional current timestamp. If provided, recorded for this track.

        Returns
        -------
        SpeedEstimate
            Detailed speed estimation outcome with validity flag.
        """
        tid = track.track_id
        if current_timestamp is not None:
            self.record_timestamp(tid, current_timestamp)

        # Check calibration status first
        if not self.calibrator.data.is_valid():
            return SpeedEstimate(
                track_id=tid,
                speed_kmh=None,
                valid=False,
                reason="calibration_unavailable",
                num_samples=len(track.trajectory),
            )

        trajectory_px = track.trajectory
        if len(trajectory_px) < 2:
            return SpeedEstimate(
                track_id=tid,
                speed_kmh=None,
                valid=False,
                reason="insufficient_samples",
                num_samples=len(trajectory_px),
            )

        # Check if points are in valid calibrated region
        # At least start and end anchors must be in valid region
        if not (self.calibrator.is_in_valid_region(trajectory_px[0]) and
                self.calibrator.is_in_valid_region(trajectory_px[-1])):
            return SpeedEstimate(
                track_id=tid,
                speed_kmh=None,
                valid=False,
                reason="outside_calibrated_region",
                num_samples=len(trajectory_px),
            )

        # Transform pixel trajectory to world coordinates (meters)
        world_pts: List[Tuple[float, float]] = []
        for pt_px in trajectory_px:
            w_pt = self.calibrator.image_to_world(pt_px)
            if w_pt is not None:
                world_pts.append(w_pt)

        if len(world_pts) < 2:
            return SpeedEstimate(
                track_id=tid,
                speed_kmh=None,
                valid=False,
                reason="world_projection_failed",
                num_samples=len(world_pts),
            )

        # Check raw steps for abnormal position jumps (discontinuity rejection)
        raw_steps = [
            math.hypot(world_pts[i][0] - world_pts[i - 1][0],
                       world_pts[i][1] - world_pts[i - 1][1])
            for i in range(1, len(world_pts))
        ]
        if raw_steps:
            med_raw = float(np.median(raw_steps))
            # If a single step is more than 3x the median and greater than 2.0 meters, reject as jump
            if any(s > max(3.0 * med_raw, 2.0) for s in raw_steps):
                return SpeedEstimate(
                    track_id=tid,
                    speed_kmh=None,
                    valid=False,
                    reason="trajectory_discontinuity",
                    num_samples=len(world_pts),
                )

        # Apply moving average smoothing on world points if enough points
        smoothed_pts = self._smooth_trajectory(world_pts)

        # Compute displacements between consecutive smoothed points
        step_distances = [
            math.hypot(smoothed_pts[i][0] - smoothed_pts[i - 1][0],
                       smoothed_pts[i][1] - smoothed_pts[i - 1][1])
            for i in range(1, len(smoothed_pts))
        ]

        if not step_distances:
            return SpeedEstimate(
                track_id=tid,
                speed_kmh=None,
                valid=False,
                reason="insufficient_displacement",
                num_samples=len(smoothed_pts),
            )

        # Total displacement in meters along the trajectory
        total_displacement_m = sum(step_distances)

        # Determine elapsed time
        timestamps = self._track_timestamps.get(tid, [])
        if len(timestamps) >= len(smoothed_pts):
            dt = timestamps[-1] - timestamps[-len(smoothed_pts)]
        else:
            # Fallback estimation using frame difference assuming ~30 FPS
            dt = (len(smoothed_pts) - 1) / 30.0

        if dt < self.min_duration_s:
            return SpeedEstimate(
                track_id=tid,
                speed_kmh=None,
                valid=False,
                reason="insufficient_duration",
                num_samples=len(smoothed_pts),
                displacement_m=total_displacement_m,
                duration_s=dt,
            )

        if total_displacement_m < self.min_track_length_m:
            return SpeedEstimate(
                track_id=tid,
                speed_kmh=None,
                valid=False,
                reason="insufficient_displacement",
                num_samples=len(smoothed_pts),
                displacement_m=total_displacement_m,
                duration_s=dt,
            )

        # Speed = (d / dt) * 3.6 [km/h]
        speed_kmh = (total_displacement_m / dt) * 3.6

        # Speed range check
        if speed_kmh < self.min_speed_kmh or speed_kmh > self.max_speed_kmh:
            return SpeedEstimate(
                track_id=tid,
                speed_kmh=float(round(speed_kmh, 1)),
                valid=False,
                reason="speed_out_of_range",
                num_samples=len(smoothed_pts),
                displacement_m=total_displacement_m,
                duration_s=dt,
            )

        estimate = SpeedEstimate(
            track_id=tid,
            speed_kmh=float(round(speed_kmh, 1)),
            valid=True,
            reason="ok",
            num_samples=len(smoothed_pts),
            displacement_m=total_displacement_m,
            duration_s=dt,
            trajectory_world=smoothed_pts,
        )
        self._cached_speeds[tid] = estimate
        return estimate

    def _smooth_trajectory(self, points: List[Tuple[float, float]]) -> List[Tuple[float, float]]:
        """Smooth world points with a moving window average."""
        if len(points) < 3:
            return points

        k = min(self.smoothing_window, len(points))
        if k % 2 == 0:
            k -= 1
        if k < 3:
            return points

        arr = np.array(points, dtype=np.float64)
        kernel = np.ones(k) / k
        pad = k // 2

        # Reflect pad to avoid edge shrinkage
        padded_x = np.pad(arr[:, 0], pad, mode="edge")
        padded_y = np.pad(arr[:, 1], pad, mode="edge")

        smoothed_x = np.convolve(padded_x, kernel, mode="valid")
        smoothed_y = np.convolve(padded_y, kernel, mode="valid")

        return [(float(x), float(y)) for x, y in zip(smoothed_x, smoothed_y)]

    def get_cached_speed(self, track_id: int) -> Optional[SpeedEstimate]:
        """Return the most recent valid speed estimate for a track ID."""
        return self._cached_speeds.get(track_id)

    def prune_track(self, track_id: int) -> None:
        """Clear memory for track when no longer active."""
        self._track_timestamps.pop(track_id, None)
        self._cached_speeds.pop(track_id, None)

    def reset(self) -> None:
        """Reset estimator state."""
        self._track_timestamps.clear()
        self._cached_speeds.clear()
