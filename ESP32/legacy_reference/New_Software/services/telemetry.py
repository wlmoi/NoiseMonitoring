"""Build existing MQTT messages; never log their sensitive location fields."""

import math

from config.telemetry import FREQUENCY_KEYS


def build_payload(result, lat, lon, gps_valid):
    """Preserve field names, ordering, coordinate representation and device identifier."""
    bands = result["leq_bands_raw"]
    if len(bands) != len(FREQUENCY_KEYS):
        raise ValueError("Unexpected frequency-band count")
    payload = {
        "no_dev": "dev_001",
        "tanda": result["second"],
        "leq_total_weighted_a": result["leq_total_weighted_a"],
        "leq_total_weighted_c": result["leq_total_weighted_c"],
        "calib_mode": result["calib_mode"],
        "leq_total": result["leq_total_raw"],
        "lat": lat,
        "lon": lon,
        "gps_valid": gps_valid,
        "batt": result.get("batt", 0.0),
    }
    payload.update(zip(FREQUENCY_KEYS, bands))
    if any(
        not isinstance(value, (int, float)) or not math.isfinite(value)
        for key, value in payload.items()
        if key != "no_dev"
    ):
        raise ValueError("Telemetry contains invalid numeric values")
    return payload
