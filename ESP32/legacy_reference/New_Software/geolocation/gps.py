"""Preserve continuous GGA fixes and last-known-fix semantics without logging location."""

import logging
import math
import multiprocessing as mp
import time

import serial


def make_gps_state():
    gps_array = mp.Array("d", [0.0, 0.0, 0.0])
    gps_lock = mp.Lock()
    gps_last_fix_time = mp.Value("d", 0.0)
    return gps_array, gps_lock, gps_last_fix_time


def gps_set(gps_array, gps_lock, gps_last_fix_time, lat, lon):
    """Atomically publish a real GPS fix in the existing shared-state layout."""
    with gps_lock:
        gps_array[0] = lat
        gps_array[1] = lon
        gps_array[2] = 1.0
        gps_last_fix_time.value = time.time()


def gps_get(gps_array, gps_lock):
    with gps_lock:
        return gps_array[0], gps_array[1], bool(gps_array[2])


def run_gps_reader(gps_array, gps_lock, gps_last_fix_time, stop_event, *, port, baud, enabled):
    """Read continuously; keep the existing one-second timeout and retry delays.

    No-fix and timeout reads retain the previous fix. Cancellation interrupts
    retry waits and always closes the serial handle. NMEA input is never logged.
    """
    logging.basicConfig(level=logging.INFO, format="%(asctime)s [GPS] %(message)s")
    logger = logging.getLogger("gps_reader")
    if not enabled:
        logger.warning("GPS disabled (GPS_ENABLED=False or pynmea2 not installed).")
        return
    try:
        import pynmea2
    except ImportError:
        logger.error("pynmea2 not installed. GPS disabled. Run: pip install pynmea2")
        return

    logger.info("GPS reader started | port=%s baud=%s | mode=continuous (NEO-6M)", port, baud)
    ser = None
    fix_count = 0

    def close_port():
        nonlocal ser
        try:
            if ser and ser.is_open:
                ser.close()
        except Exception as error:
            logger.warning("GPS port cleanup failed (%s).", type(error).__name__)
        finally:
            ser = None

    try:
        while not stop_event.is_set():
            if not ser or not ser.is_open:
                try:
                    ser = serial.Serial(port, baud, timeout=1)
                    logger.info("GPS serial connection opened.")
                except (serial.SerialException, OSError) as error:
                    logger.error(
                        "Cannot open GPS connection (%s). Retry in 10s...", type(error).__name__
                    )
                    close_port()
                    stop_event.wait(10)
                    continue
            try:
                raw = ser.readline()
            except (serial.SerialException, OSError) as error:
                logger.warning("GPS read failed (%s). Re-opening port...", type(error).__name__)
                close_port()
                stop_event.wait(2)
                continue
            if not raw:
                continue
            line = raw.decode("ascii", errors="replace").strip()
            if not line.startswith("$"):
                continue
            try:
                msg = pynmea2.parse(line)
            except pynmea2.ParseError:
                logger.debug("Ignoring malformed GPS sentence.")
                continue
            if not isinstance(msg, pynmea2.types.talker.GGA):
                continue
            try:
                if not msg.gps_qual or int(msg.gps_qual) <= 0:
                    continue
                lat, lon = float(msg.latitude), float(msg.longitude)
                if not (
                    math.isfinite(lat)
                    and math.isfinite(lon)
                    and -90 <= lat <= 90
                    and -180 <= lon <= 180
                ):
                    raise ValueError("Invalid GPS fix")
            except (ValueError, TypeError, OverflowError):
                logger.warning("Ignoring invalid GPS fix.")
                continue
            gps_set(gps_array, gps_lock, gps_last_fix_time, lat, lon)
            fix_count += 1
            if fix_count == 1 or fix_count % 60 == 0:
                logger.info("GPS fix received (#%s).", fix_count)
    except Exception as error:
        # Parser/driver exceptions can include raw NMEA: never print their text.
        logger.error("GPS reader failed unexpectedly (%s).", type(error).__name__)
        raise RuntimeError("GPS reader failed unexpectedly") from None
    finally:
        close_port()
        logger.info("GPS reader stopped.")
