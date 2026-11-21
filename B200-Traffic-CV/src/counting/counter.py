"""
VehicleCounter: Line-crossing event detection and interval aggregation.

Supports configurable counting lines from counting.yaml with direction
filtering, duplicate prevention, and 60-second interval counters.
"""

from __future__ import annotations

import logging
import uuid
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Set, Tuple

import numpy as np
import yaml

from src.tracking.tracker import Track

logger = logging.getLogger(__name__)

VEHICLE_CLASSES = ["motorcycle", "car", "van", "heavy_vehicle"]


@dataclass
class CountingLine:
    """A named, directed line segment defined in normalised [0,1] image coords."""

    id: str
    name: str
    start_norm: Tuple[float, float]  # (x, y) normalised
    end_norm: Tuple[float, float]    # (x, y) normalised
    direction: str                   # "top_to_bottom" | "bottom_to_top" | "both"
    min_track_length: int = 5
    cooldown_frames: int = 10


@dataclass
class CrossingEvent:
    """One recorded line-crossing by a tracked vehicle."""

    event_id: uuid.UUID
    track_id: int
    class_id: int
    class_name: str
    crossing_timestamp: float
    line_id: str
    direction: str    # "forward" | "backward"
    interval_id: int  # int(timestamp // 60)


def _empty_class_counts() -> Dict[str, int]:
    return {cls: 0 for cls in VEHICLE_CLASSES}


class VehicleCounter:
    """
    Counts vehicles crossing configurable counting lines.

    Parameters
    ----------
    lines:
        List of CountingLine definitions.  Can also be populated via
        ``load_config()``.
    """

    def __init__(self, lines: Optional[List[CountingLine]] = None) -> None:
        self._lines: List[CountingLine] = lines or []
        # (track_id, line_id) → already counted (duplicate prevention)
        self._counted: Set[Tuple[int, str]] = set()
        # Previous ground_anchor per track_id
        self._prev_anchors: Dict[int, Tuple[float, float]] = {}
        # Per-interval per-class counts
        self._interval_counts: Dict[int, Dict[str, int]] = {}
        # Cumulative totals
        self._cumulative: Dict[str, int] = _empty_class_counts()
        # All crossing events (append-only)
        self._events: List[CrossingEvent] = []

    # ------------------------------------------------------------------
    # Configuration
    # ------------------------------------------------------------------

    @classmethod
    def load_config(cls, config_path: str) -> "VehicleCounter":
        """
        Construct VehicleCounter from a counting YAML config file.

        Expected structure::

            counting:
              lines:
                - id: LINE_01
                  name: "Main Counting Line"
                  start: [0.0, 0.5]
                  end: [1.0, 0.5]
                  direction: top_to_bottom
        """
        try:
            with open(config_path, "r", encoding="utf-8") as fh:
                config = yaml.safe_load(fh)
            lines_cfg = config.get("counting", {}).get("lines", [])
            lines = []
            for lc in lines_cfg:
                lines.append(
                    CountingLine(
                        id=lc["id"],
                        name=lc.get("name", lc["id"]),
                        start_norm=tuple(lc["start"]),
                        end_norm=tuple(lc["end"]),
                        direction=lc.get("direction", "both"),
                        min_track_length=int(lc.get("min_track_length", 5)),
                        cooldown_frames=int(lc.get("cooldown_frames", 10)),
                    )
                )
            logger.info("Loaded %d counting lines from %s", len(lines), config_path)
            return cls(lines=lines)
        except Exception as exc:
            logger.error("Failed to load counting config %s: %s", config_path, exc)
            return cls()

    # ------------------------------------------------------------------
    # Geometry helpers
    # ------------------------------------------------------------------

    @staticmethod
    def _denorm(
        pt_norm: Tuple[float, float], w: int, h: int
    ) -> Tuple[float, float]:
        return pt_norm[0] * w, pt_norm[1] * h

    @staticmethod
    def _cross_product(
        a: Tuple[float, float],
        b: Tuple[float, float],
        p: Tuple[float, float],
    ) -> float:
        """Signed 2-D cross product of (b-a) × (p-a)."""
        return (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0])

    def _segments_cross(
        self,
        p1: Tuple[float, float],
        p2: Tuple[float, float],
        a: Tuple[float, float],
        b: Tuple[float, float],
    ) -> bool:
        """
        True if segment p1→p2 (track movement) crosses segment a→b (line).
        Uses sign-change of cross-products.
        """
        d1 = self._cross_product(a, b, p1)
        d2 = self._cross_product(a, b, p2)
        d3 = self._cross_product(p1, p2, a)
        d4 = self._cross_product(p1, p2, b)

        if ((d1 > 0 and d2 < 0) or (d1 < 0 and d2 > 0)) and (
            (d3 > 0 and d4 < 0) or (d3 < 0 and d4 > 0)
        ):
            return True
        return False

    def _crossing_direction(
        self,
        prev: Tuple[float, float],
        curr: Tuple[float, float],
        line: CountingLine,
        w: int,
        h: int,
    ) -> Optional[str]:
        """
        Determine crossing direction string or None if no crossing or wrong direction.
        In computer vision image coords (y increases downward):
        - top_to_bottom: moving downward (prev[1] < curr[1])
        - bottom_to_top: moving upward (prev[1] > curr[1])
        """
        a = self._denorm(line.start_norm, w, h)
        b = self._denorm(line.end_norm, w, h)

        if not self._segments_cross(prev, curr, a, b):
            return None

        dx_line = b[0] - a[0]
        dy_line = b[1] - a[1]

        if abs(dx_line) >= abs(dy_line):
            # More horizontal line
            is_top_to_bottom = (prev[1] < curr[1])
            is_bottom_to_top = (prev[1] > curr[1])
        else:
            # More vertical line
            is_top_to_bottom = (prev[0] < curr[0])
            is_bottom_to_top = (prev[0] > curr[0])

        if line.direction == "both":
            return "top_to_bottom" if is_top_to_bottom else "bottom_to_top"
        if line.direction in ("top_to_bottom", "forward") and is_top_to_bottom:
            return "top_to_bottom"
        if line.direction in ("bottom_to_top", "backward") and is_bottom_to_top:
            return "bottom_to_top"
        return None

    # ------------------------------------------------------------------
    # Core processing
    # ------------------------------------------------------------------

    def process_tracks(
        self,
        tracks: List[Track],
        frame_shape: Tuple[int, int, int],
        timestamp: float,
    ) -> List[CrossingEvent]:
        """
        Detect line crossings for the current set of active tracks.

        Parameters
        ----------
        tracks:
            Active tracks for the current frame (from VehicleTracker).
        frame_shape:
            ``(H, W, C)`` of the frame, used to denormalise line coords.
        timestamp:
            Monotonic or UTC timestamp (seconds) for interval assignment.

        Returns
        -------
        List[CrossingEvent]
            New crossing events detected in this call.
        """
        h, w = frame_shape[0], frame_shape[1]
        interval_id = int(timestamp // 60)
        new_events: List[CrossingEvent] = []

        active_ids = {t.track_id for t in tracks}

        for track in tracks:
            tid = track.track_id
            curr = track.ground_anchor
            prev = self._prev_anchors.get(tid)

            # Only detect crossings when we have a previous position
            if prev is not None:
                for line in self._lines:
                    key = (tid, line.id)
                    if key in self._counted:
                        continue

                    # Skip if track has too few observations
                    if len(track.trajectory) < line.min_track_length:
                        continue

                    direction = self._crossing_direction(prev, curr, line, w, h)
                    if direction is None:
                        continue

                    event = CrossingEvent(
                        event_id=uuid.uuid4(),
                        track_id=tid,
                        class_id=track.class_id,
                        class_name=track.class_name,
                        crossing_timestamp=timestamp,
                        line_id=line.id,
                        direction=direction,
                        interval_id=interval_id,
                    )
                    new_events.append(event)
                    self._events.append(event)
                    self._counted.add(key)

                    # Update interval counter
                    if interval_id not in self._interval_counts:
                        self._interval_counts[interval_id] = _empty_class_counts()
                    cls_name = track.class_name
                    if cls_name in self._interval_counts[interval_id]:
                        self._interval_counts[interval_id][cls_name] += 1
                    else:
                        logger.warning("Unknown class name in event: %s", cls_name)

                    # Update cumulative
                    if cls_name in self._cumulative:
                        self._cumulative[cls_name] += 1

                    logger.info(
                        "Crossing: track=%d class=%s line=%s dir=%s interval=%d",
                        tid, track.class_name, line.id, direction, interval_id,
                    )

            # Update previous position (even if no crossing this frame)
            self._prev_anchors[tid] = curr

        # Prune tracks that are no longer active to avoid stale entries
        stale = set(self._prev_anchors.keys()) - active_ids
        for tid in stale:
            # Remove from prev_anchors but NOT from _counted
            # (a re-appearing track with same ID must NOT be re-counted)
            self._prev_anchors.pop(tid, None)

        return new_events

    # ------------------------------------------------------------------
    # Query
    # ------------------------------------------------------------------

    def get_interval_counts(self, interval_id: int) -> Dict[str, int]:
        """Return per-class counts for the given 60-second interval."""
        return dict(self._interval_counts.get(interval_id, _empty_class_counts()))

    def get_cumulative_counts(self) -> Dict[str, int]:
        """Return cumulative per-class counts since the counter was created."""
        return dict(self._cumulative)

    def get_all_events(self) -> List[CrossingEvent]:
        """Return a snapshot of all recorded crossing events."""
        return list(self._events)

    def add_line(self, line: CountingLine) -> None:
        """Dynamically add a new counting line."""
        self._lines.append(line)
        logger.info("Added counting line: %s", line.id)

    def reset(self) -> None:
        """Clear all state (use only between unrelated sessions)."""
        self._counted.clear()
        self._prev_anchors.clear()
        self._interval_counts.clear()
        self._cumulative = _empty_class_counts()
        self._events.clear()
        logger.info("VehicleCounter reset")
