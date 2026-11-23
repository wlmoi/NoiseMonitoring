"""
B200-Traffic-CV — Sixty-Second Traffic Aggregator

Aggregates vehicle crossing events and valid speed estimates into a structured
60-second record. Provides interface for acoustic data fusion (LAeq_60s_dBA).

Requirements: CV-10, Step 7.
"""
from __future__ import annotations

import json
import logging
from dataclasses import asdict, dataclass, field
from datetime import datetime, timezone
from pathlib import Path
from typing import Dict, List, Optional, Union

from src.counting.counter import CrossingEvent
from src.speed.estimator import SpeedEstimate

logger = logging.getLogger(__name__)

VEHICLE_CLASSES = ["motorcycle", "car", "van", "heavy_vehicle"]


@dataclass
class TrafficRecord:
    """Standardized 60-second traffic measurement record."""
    node_id: str
    interval_start: str  # ISO 8601 UTC timestamp e.g. "2026-11-21T06:00:00Z"
    interval_end: str    # ISO 8601 UTC timestamp e.g. "2026-11-21T06:01:00Z"
    vehicle_count: Dict[str, int]
    total_vehicle_count: int
    average_speed_kmh: Optional[float]
    valid_speed_samples: int
    laeq_60s_dba: Optional[float] = None
    valid: bool = True
    quality_flags: List[str] = field(default_factory=list)

    def to_dict(self) -> dict:
        """Convert record to dictionary matching the B200 JSON schema."""
        return {
            "node_id": self.node_id,
            "interval_start": self.interval_start,
            "interval_end": self.interval_end,
            "vehicle_count": {cls: self.vehicle_count.get(cls, 0) for cls in VEHICLE_CLASSES},
            "total_vehicle_count": self.total_vehicle_count,
            "average_speed_kmh": self.average_speed_kmh,
            "valid_speed_samples": self.valid_speed_samples,
            "laeq_60s_dba": self.laeq_60s_dba,
            "valid": self.valid,
            "quality_flags": list(self.quality_flags),
        }

    def to_json(self, indent: int = 2) -> str:
        """Serialize record to JSON string (UTF-8, sorted keys)."""
        return json.dumps(self.to_dict(), indent=indent, sort_keys=True)


class TrafficAggregator:
    """Aggregates vehicle observations into periodic 60-second structured records."""

    def __init__(self, node_id: str = "NODE_01", records_dir: Optional[Union[str, Path]] = None) -> None:
        self.node_id = node_id
        if records_dir:
            p = Path(records_dir)
            if not p.is_absolute():
                project_root = Path(__file__).resolve().parent.parent
                p = project_root / p
        else:
            project_root = Path(__file__).resolve().parent.parent.parent
            p = project_root / "artifacts" / "records"
        self.records_dir = p
        self.records_dir.mkdir(parents=True, exist_ok=True)
        self._history: List[TrafficRecord] = []

    @staticmethod
    def format_iso_timestamp(timestamp_s: float) -> str:
        """Format UNIX/monotonic epoch timestamp into standard ISO 8601 UTC string."""
        dt = datetime.fromtimestamp(timestamp_s, tz=timezone.utc)
        return dt.strftime("%Y-%m-%dT%H:%M:%SZ")

    def aggregate(
        self,
        interval_id: int,
        crossing_events: List[CrossingEvent],
        speed_estimates: List[SpeedEstimate],
        laeq_60s_dba: Optional[float] = None,
        base_timestamp: Optional[float] = None,
        calibration_valid: bool = True,
    ) -> TrafficRecord:
        """
        Produce one 60-second structured record for interval_id.

        Parameters
        ----------
        interval_id:
            Integer interval index = int(timestamp // 60).
        crossing_events:
            All crossing events associated with this interval.
        speed_estimates:
            All speed estimates associated with vehicles in this interval.
        laeq_60s_dba:
            Optional 60-second equivalent continuous sound level in dBA.
        base_timestamp:
            Optional reference epoch time; if None, uses interval_id * 60.
        calibration_valid:
            Boolean flag indicating if camera geometry is calibrated.
        """
        # Half-open interval [interval_start, interval_end)
        start_epoch = base_timestamp if base_timestamp is not None else float(interval_id * 60)
        end_epoch = start_epoch + 60.0

        interval_start_iso = self.format_iso_timestamp(start_epoch)
        interval_end_iso = self.format_iso_timestamp(end_epoch)

        # Count vehicles per class in exact order
        counts = {cls: 0 for cls in VEHICLE_CLASSES}
        for ev in crossing_events:
            cls_name = ev.class_name
            if cls_name in counts:
                counts[cls_name] += 1
            else:
                logger.warning("Unrecognized class in event: %s", cls_name)

        total_count = sum(counts.values())

        # Collect unique valid speed estimates per vehicle track
        valid_speeds: Dict[int, float] = {}
        for sp in speed_estimates:
            if sp.valid and sp.speed_kmh is not None:
                valid_speeds[sp.track_id] = sp.speed_kmh

        valid_speed_samples = len(valid_speeds)
        if valid_speed_samples > 0:
            avg_speed: Optional[float] = float(round(sum(valid_speeds.values()) / valid_speed_samples, 2))
        else:
            avg_speed = None

        quality_flags: List[str] = []
        if not calibration_valid:
            quality_flags.append("calibration_unavailable")
        if total_count == 0:
            quality_flags.append("zero_traffic")
        if valid_speed_samples == 0 and total_count > 0:
            quality_flags.append("no_valid_speeds")

        is_valid = True
        record = TrafficRecord(
            node_id=self.node_id,
            interval_start=interval_start_iso,
            interval_end=interval_end_iso,
            vehicle_count=counts,
            total_vehicle_count=total_count,
            average_speed_kmh=avg_speed,
            valid_speed_samples=valid_speed_samples,
            laeq_60s_dba=laeq_60s_dba,
            valid=is_valid,
            quality_flags=quality_flags,
        )

        self._history.append(record)
        return record

    def save_record(self, record: TrafficRecord) -> Path:
        """Write a traffic record to a local JSON file in records directory."""
        filename = f"traffic_{record.node_id}_{record.interval_start.replace(':', '-')}.json"
        out_path = self.records_dir / filename
        out_path.write_text(record.to_json(), encoding="utf-8")
        logger.info("Saved traffic record to %s", out_path)
        return out_path

    def get_history(self) -> List[TrafficRecord]:
        """Return history of all aggregated records."""
        return list(self._history)
