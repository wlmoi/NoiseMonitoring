#!/usr/bin/env python3
"""
Integrated Noise Monitoring System
ESP32-S3 (audio via USB) + GPS NEO-6M (location via GPIO UART)
"""

import multiprocessing as mp
import serial
import struct
import numpy as np
import time
import logging
from queue import Empty, Full

from config.features import calibration_path, soundscape_path
from core.acoustics import _leq_average as _leq_average
from core.calibration import acoustic_fingerprint, load_profile
from geolocation.gps import gps_get as gps_get, gps_set as gps_set, make_gps_state as make_gps_state
from geolocation.gps import run_gps_reader
from hardware.frames import decode_audio_frame
from services.publisher import run_publisher
from services.soundscape import SoundscapeRecorder
from ui.plotting import plot_result
from utils.ring_buffer import RingBuffer as RingBuffer
from scipy import signal
import paho.mqtt.client as mqtt

try:
    import pynmea2 as pynmea2  # Preserve the availability check and legacy module export.

    PYNMEA2_AVAILABLE = True
except ImportError:
    PYNMEA2_AVAILABLE = False
    print("[WARNING] pynmea2 not installed. GPS disabled. pip3 install pynmea2")


# CONFIGURATION


UART_PORT = "/dev/ttyACM0"
UART_BAUD = 115200
SAMPLE_RATE = 48000
SAMPLES_SHORT = 6000
PACKETS_PER_SECOND = 8

FRAME_START_MARKER = 0xAA55AA55
FRAME_END_MARKER = 0x55AA55AA

GPS_PORT = "/dev/ttyAMA0"
GPS_BAUD = 9600
GPS_UPDATE_INTERVAL_SEC = 300
GPS_READ_TIMEOUT_SEC = 90
GPS_ENABLED = PYNMEA2_AVAILABLE

OCTAVE_FRACTION = 3
OCTAVE_ORDER = 6
FREQ_LIMITS = [20, 20000]

MIC_SENSITIVITY = -26  # dBFS
MIC_REF_DB = 94.0  # dB SPL reference (1 Pa)
MIC_OFFSET_DB = 0.0  # 3.0103       # 2-channel correction (keep if mono: set 0)
MIC_BITS = 24
MIC_REF_AMPL = pow(10, MIC_SENSITIVITY / 20) * ((1 << (MIC_BITS - 1)) - 1)

WEIGHTING_A = "A"
WEIGHTING_C = "C"

DISPLAY_MODE = "second"  # 'second' or 'minute'
SECONDS_PER_MINUTE = 60

if DISPLAY_MODE not in ("second", "minute"):
    raise ValueError(f"Invalid DISPLAY_MODE '{DISPLAY_MODE}'.")

# Serial reconnect
SERIAL_RECONNECT_DELAY_SEC = 2  # seconds to wait before reopening USB port

# Frame layout
HEADER_FMT = "<II5f"
HEADER_SIZE = struct.calcsize(HEADER_FMT)  # 28 bytes including start marker
FRAME_SIZE = HEADER_SIZE + (SAMPLES_SHORT * 4) + 4  # 24032 bytes

RAW_QUEUE_SIZE = 50
RESULT_QUEUE_SIZE = 20

PLOT_SECONDS_RAW = [30, 50]

MQTT_HOST = "localhost"
MQTT_PORT = 1883
MQTT_TOPIC = "kebisingan/alat1"

# Leq diagnostic: print raw RMS / peak / Leq every N seconds (0 = disable)
LEQ_DIAGNOSTIC_INTERVAL = 5


# HELPERS


def _resolve_plot_seconds(plot_seconds, display_mode, secs_per_min):
    if display_mode == "second":
        return list(plot_seconds)
    snapped = [max(secs_per_min, round(s / secs_per_min) * secs_per_min) for s in plot_seconds]
    if snapped != list(plot_seconds):
        logging.warning(f"PLOT_SECONDS snapped to minute boundaries → {snapped}")
    seen = set()
    return [x for x in snapped if not (x in seen or seen.add(x))]


PLOT_SECONDS = _resolve_plot_seconds(PLOT_SECONDS_RAW, DISPLAY_MODE, SECONDS_PER_MINUTE)

A_WEIGHTING_CORRECTIONS = np.array(
    [
        -50.5,
        -44.7,
        -39.4,
        -34.6,
        -30.2,
        -26.2,
        -22.5,
        -19.1,
        -16.1,
        -13.4,
        -10.9,
        -8.6,
        -6.6,
        -4.8,
        -3.2,
        -1.9,
        -0.8,
        0.0,
        0.6,
        1.0,
        1.2,
        1.3,
        1.2,
        1.0,
        0.5,
        -0.1,
        -1.1,
        -2.5,
        -4.3,
        -6.6,
        -9.3,
    ]
)
C_WEIGHTING_CORRECTIONS = np.array(
    [
        -6.2,
        -4.4,
        -3.0,
        -2.0,
        -1.3,
        -0.8,
        -0.5,
        -0.3,
        -0.2,
        -0.1,
        0.0,
        0.0,
        0.0,
        0.0,
        0.0,
        0.0,
        0.0,
        0.0,
        0.0,
        0.0,
        0.0,
        0.0,
        0.0,
        -0.1,
        -0.2,
        -0.3,
        -0.5,
        -0.8,
        -1.3,
        -2.0,
        -3.0,
    ]
)

WEIGHTING_DICT = {"A": A_WEIGHTING_CORRECTIONS, "C": C_WEIGHTING_CORRECTIONS}


# PROCESS 0: GPS READER


def gps_reader_process(
    gps_array,
    gps_lock,
    gps_last_fix_time,
    stop_event,
    update_interval=GPS_UPDATE_INTERVAL_SEC,
    read_timeout=GPS_READ_TIMEOUT_SEC,
):
    """Legacy entry point; interval arguments remain accepted and unused as before."""
    run_gps_reader(
        gps_array,
        gps_lock,
        gps_last_fix_time,
        stop_event,
        port=GPS_PORT,
        baud=GPS_BAUD,
        enabled=GPS_ENABLED,
    )


# PROCESS 1: SERIAL READER


def serial_reader_process(
    raw_queue,
    stat_pkt_received,
    stat_pkt_corrupted,
    stat_pkt_dropped,
    stop_event,
):
    logging.basicConfig(level=logging.INFO, format="%(asctime)s [Reader] %(message)s")
    logger = logging.getLogger()

    start_marker_bytes = struct.pack("<I", FRAME_START_MARKER)

    # ── Outer reconnect loop ─────────────────────────────────────────────────
    # Instead of dying on a USB disconnect, we log the error, wait briefly,
    # and reopen the port. This keeps the process alive indefinitely.
    while not stop_event.is_set():
        ser = None
        try:
            logger.info(f"Opening {UART_PORT} ...")
            ser = serial.Serial(UART_PORT, UART_BAUD, timeout=0)
            buffer = RingBuffer(capacity=FRAME_SIZE * 10)
            logger.info(f"Audio USB connected | frame={FRAME_SIZE}B")

            # ── Inner read loop ──────────────────────────────────────────────
            while not stop_event.is_set():
                try:
                    chunk = ser.read(8192)
                except serial.SerialException as e:
                    logger.warning("USB read failed (%s).", type(e).__name__)
                    logger.warning(
                        f"ESP32 disconnected — reconnecting in {SERIAL_RECONNECT_DELAY_SEC}s..."
                    )
                    break

                if not chunk:
                    time.sleep(0.001)
                    continue

                buffer.extend(chunk)

                while len(buffer) >= FRAME_SIZE:
                    first_bytes = buffer.get_bytes(4)
                    if first_bytes != start_marker_bytes:
                        idx = buffer.find(start_marker_bytes)
                        if idx == -1:
                            buffer.consume(max(0, len(buffer) - 3))
                            break
                        buffer.consume(idx)
                        continue

                    frame_bytes = buffer.get_bytes(FRAME_SIZE)
                    if frame_bytes is None:
                        break

                    end_marker = struct.unpack("<I", frame_bytes[-4:])[0]
                    if end_marker != FRAME_END_MARKER:
                        with stat_pkt_corrupted.get_lock():
                            stat_pkt_corrupted.value += 1
                        buffer.consume(1)
                        continue

                    try:
                        packet = decode_audio_frame(
                            frame_bytes,
                            header_fmt=HEADER_FMT,
                            sample_count=SAMPLES_SHORT,
                            start_marker=FRAME_START_MARKER,
                            end_marker=FRAME_END_MARKER,
                            logger=logger,
                        )

                        try:
                            raw_queue.put_nowait(packet)
                            with stat_pkt_received.get_lock():
                                stat_pkt_received.value += 1
                        except Full:
                            with stat_pkt_dropped.get_lock():
                                stat_pkt_dropped.value += 1

                    except (ValueError, struct.error) as e:
                        logger.warning("Invalid audio frame (%s).", type(e).__name__)
                        with stat_pkt_corrupted.get_lock():
                            stat_pkt_corrupted.value += 1

                    buffer.consume(FRAME_SIZE)

        except serial.SerialException as e:
            logger.error("Cannot open audio connection (%s).", type(e).__name__)
        except Exception as e:
            logger.error("Unexpected audio reader failure (%s).", type(e).__name__)
        finally:
            if ser and ser.is_open:
                try:
                    ser.close()
                except Exception as e:
                    logger.warning("Audio port cleanup failed (%s).", type(e).__name__)

        if not stop_event.is_set():
            logger.info(f"Reconnecting in {SERIAL_RECONNECT_DELAY_SEC}s...")
            stop_event.wait(SERIAL_RECONNECT_DELAY_SEC)

    logger.info("Serial Reader stopped.")


# FILTER BANK


class OctaveFilterBank:
    def __init__(self, fs, fraction, order, limits):
        from octave_filter import getansifrequencies, _downsamplingfactor

        freq, freq_d, freq_u = getansifrequencies(fraction, limits)
        nyquist = fs / 2
        valid_idx = [i for i, f in enumerate(freq_u) if f < nyquist]

        self.freq = [freq[i] for i in valid_idx]
        freq_d = [freq_d[i] for i in valid_idx]
        freq_u = [freq_u[i] for i in valid_idx]
        self.factor = _downsamplingfactor(freq_u, fs)

        self.sos_filters = []
        for lower, upper, fac in zip(freq_d, freq_u, self.factor):
            fsd = fs / fac
            sos = signal.butter(
                N=order,
                Wn=np.array([lower, upper]) / (fsd / 2),
                btype="bandpass",
                analog=False,
                output="sos",
            )
            self.sos_filters.append(sos)

        self._resample_factors = [int(round(f)) for f in self.factor]

    def filter_signal_to_leq_bands(self, x):
        leq_bands = np.zeros(len(self.freq))
        for idx, (sos, down) in enumerate(zip(self.sos_filters, self._resample_factors)):
            sd = signal.resample_poly(x, up=1, down=down) if down > 1 else x
            y = signal.sosfilt(sos, sd)
            rms = np.sqrt(np.mean(y**2))
            leq_bands[idx] = (
                MIC_OFFSET_DB + MIC_REF_DB + 20 * np.log10(rms / MIC_REF_AMPL)
                if rms > 1e-10
                else 0.0
            )
        return leq_bands


# PROCESS 2: OCTAVE ANALYZER


def octave_leq_analyzer_process(
    raw_queue,
    result_queue,
    weighting_a,
    weighting_c,
    display_mode,
    stat_second,
    stop_event,
):
    logging.basicConfig(level=logging.INFO, format="%(asctime)s [Analyzer] %(message)s")
    logger = logging.getLogger()

    logger.info(f"Analyzer started | mode={display_mode}")
    logger.info(f"MIC_SENSITIVITY  = {MIC_SENSITIVITY} dBFS")
    logger.info(
        f"MIC_REF_AMPL     = {MIC_REF_AMPL:.1f}  (expected RMS of a 94 dBSPL / 1 Pa sine wave)"
    )
    logger.info(f"MIC_BITS         = {MIC_BITS}")
    logger.info(f"MIC_OFFSET_DB    = {MIC_OFFSET_DB}")
    logger.info(f"MIC_REF_DB       = {MIC_REF_DB}")

    filter_bank = OctaveFilterBank(SAMPLE_RATE, OCTAVE_FRACTION, OCTAVE_ORDER, FREQ_LIMITS)
    weighting_corrections_a = WEIGHTING_DICT[weighting_a]
    weighting_corrections_c = WEIGHTING_DICT[weighting_c]
    profile_path = calibration_path()
    profile = None
    if profile_path:
        fingerprint = acoustic_fingerprint(
            SAMPLE_RATE,
            MIC_REF_AMPL,
            MIC_OFFSET_DB,
            weighting_corrections_a,
            weighting_corrections_c,
        )
        profile = load_profile(profile_path, fingerprint)
        logger.info("Measured calibration profile loaded; hardware gain remains unchanged.")
    mapping_enabled = bool(soundscape_path())
    extension_enabled = profile is not None or mapping_enabled
    window_gains = []
    window_modes = []
    interval_statuses = set()
    last_calibration_status = None
    potentially_clipped = False

    packet_counter = 0
    all_samples = np.zeros(SAMPLES_SHORT * PACKETS_PER_SECOND, dtype=np.float32)
    second_count = 1
    current_batt = 0.0
    last_diag_second = 0

    n_bands = len(filter_bank.freq)
    minute_buffer_bands = np.zeros((SECONDS_PER_MINUTE, n_bands), dtype=np.float64)
    minute_buffer_total_raw = np.zeros(SECONDS_PER_MINUTE, dtype=np.float64)
    minute_buffer_total_weighted_a = np.zeros(SECONDS_PER_MINUTE, dtype=np.float64)
    minute_buffer_total_weighted_c = np.zeros(SECONDS_PER_MINUTE, dtype=np.float64)
    minute_second_idx = 0

    while not stop_event.is_set():
        try:
            packet = raw_queue.get(timeout=1.0)
        except Empty:
            continue

        raw_samples = packet["raw_samples"]
        calib = packet["calib"]
        samples = raw_samples * calib
        current_batt = packet["batt"]
        current_mode = packet.get("calib_mode", 0)
        if extension_enabled:
            window_gains.append(calib)
            window_modes.append(current_mode)
        if mapping_enabled:
            potentially_clipped |= bool(np.max(np.abs(raw_samples)) >= (1 << (MIC_BITS - 1)) - 1)

        active_display_mode = "second" if current_mode == 1 else "minute"

        start_idx = packet_counter * SAMPLES_SHORT
        all_samples[start_idx : start_idx + SAMPLES_SHORT] = samples
        packet_counter += 1

        if packet_counter < PACKETS_PER_SECOND:
            continue

        # 1 second Leq
        leq_bands_raw = filter_bank.filter_signal_to_leq_bands(all_samples)
        leq_bands_weighted_a = leq_bands_raw + weighting_corrections_a
        leq_bands_weighted_c = leq_bands_raw + weighting_corrections_c

        linear_sum_w_a = np.sum(10 ** (leq_bands_weighted_a / 10))
        leq_total_weighted_a = 10 * np.log10(linear_sum_w_a) if linear_sum_w_a > 1e-10 else 0.0

        linear_sum_w_c = np.sum(10 ** (leq_bands_weighted_c / 10))
        leq_total_weighted_c = 10 * np.log10(linear_sum_w_c) if linear_sum_w_c > 1e-10 else 0.0

        linear_sum_r = np.sum(10 ** (leq_bands_raw / 10))
        leq_total_raw = 10 * np.log10(linear_sum_r) if linear_sum_r > 1e-10 else 0.0

        calibration_status = "legacy_unverified"
        if extension_enabled and any(mode == 1 for mode in window_modes):
            calibration_status = "calibration_mode"
        if profile is not None:
            if any(mode == 1 for mode in window_modes):
                calibration_status = "calibration_mode"
            elif not profile.matches_gain(window_gains):
                calibration_status = "profile_bypassed_gain"
            else:
                candidate = profile.correct(
                    leq_bands_raw, weighting_corrections_a, weighting_corrections_c
                )
                if profile.covers_levels(candidate[1], candidate[2]):
                    leq_bands_raw, leq_total_raw, leq_total_weighted_a, leq_total_weighted_c = (
                        candidate
                    )
                    calibration_status = "profile_applied"
                else:
                    calibration_status = "profile_bypassed_range"
            if calibration_status != last_calibration_status:
                if calibration_status == "profile_bypassed_gain":
                    logger.warning(
                        "Calibration profile bypassed: gain changed or mixed within a window."
                    )
                elif calibration_status == "profile_bypassed_range":
                    logger.warning("Calibration profile bypassed: level outside validated range.")
                else:
                    logger.info("Calibration state: %s", calibration_status)
                last_calibration_status = calibration_status
        interval_statuses.add(calibration_status)

        # Diagnostic logging
        # Prints every LEQ_DIAGNOSTIC_INTERVAL seconds so can trace value
        if (
            LEQ_DIAGNOSTIC_INTERVAL > 0
            and second_count - last_diag_second >= LEQ_DIAGNOSTIC_INTERVAL
        ):
            last_diag_second = second_count
            rms_raw = float(np.sqrt(np.mean(raw_samples**2)))
            rms_cal = float(np.sqrt(np.mean(all_samples**2)))
            peak_cal = float(np.max(np.abs(all_samples)))
            logger.info(
                f"[DIAG s={second_count}] "
                f"calib={calib:.4f}  "
                f"rms_raw={rms_raw:.1f}  "
                f"rms_calibrated={rms_cal:.1f}  "
                f"peak_calibrated={peak_cal:.1f}  "
                f"MIC_REF_AMPL={MIC_REF_AMPL:.1f}  "
                f"LZeq={leq_total_raw:.1f}dB  "
                f"LAeq={leq_total_weighted_a:.1f}dB  "
                f"LCeq={leq_total_weighted_c:.1f}dB"
            )

        timestamp = time.strftime("%H:%M:%S")

        if active_display_mode == "second":
            minute_second_idx = 0
            interval_statuses = {calibration_status}
            result = {
                "leq_total_weighted_a": float(leq_total_weighted_a),
                "leq_total_weighted_c": float(leq_total_weighted_c),
                "leq_total_raw": float(leq_total_raw),
                "leq_bands_raw": leq_bands_raw.tolist(),
                "freq_bands": filter_bank.freq,
                "display_mode": "second",
                "timestamp": timestamp,
                "batt": float(current_batt),
                "second": second_count,
                "label": f"Second #{second_count}",
                "gain": calib,
                "calib_mode": int(current_mode),
            }
            if extension_enabled:
                result["_calibration_status"] = calibration_status
            if mapping_enabled:
                result.update(
                    _measurement_end_unix=time.time(),
                    _measurement_duration_sec=1,
                    _potentially_clipped=potentially_clipped,
                )
            interval_statuses.clear()
            potentially_clipped = False
            try:
                result_queue.put_nowait(result)
            except Full:
                logger.warning("Result queue full; dropping newest measurement.")

        elif active_display_mode == "minute":
            minute_buffer_bands[minute_second_idx] = leq_bands_raw
            minute_buffer_total_raw[minute_second_idx] = leq_total_raw
            minute_buffer_total_weighted_a[minute_second_idx] = leq_total_weighted_a
            minute_buffer_total_weighted_c[minute_second_idx] = leq_total_weighted_c
            minute_second_idx += 1

            if minute_second_idx >= SECONDS_PER_MINUTE:
                minute_count = second_count // SECONDS_PER_MINUTE
                leq_1min_bands_raw = _leq_average(minute_buffer_bands, SECONDS_PER_MINUTE)
                leq_1min_total_raw = float(
                    _leq_average(minute_buffer_total_raw, SECONDS_PER_MINUTE)
                )
                leq_1min_total_w_a = float(
                    _leq_average(minute_buffer_total_weighted_a, SECONDS_PER_MINUTE)
                )
                leq_1min_total_w_c = float(
                    _leq_average(minute_buffer_total_weighted_c, SECONDS_PER_MINUTE)
                )

                result = {
                    "leq_total_weighted_a": leq_1min_total_w_a,
                    "leq_total_weighted_c": leq_1min_total_w_c,
                    "leq_total_raw": leq_1min_total_raw,
                    "leq_bands_raw": leq_1min_bands_raw.tolist(),
                    "freq_bands": filter_bank.freq,
                    "display_mode": "minute",
                    "timestamp": timestamp,
                    "batt": float(current_batt),
                    "second": second_count,
                    "minute": minute_count,
                    "label": f"Minute #{minute_count} (second #{second_count})",
                    "gain": calib,
                    "calib_mode": int(current_mode),
                }
                if extension_enabled:
                    result["_calibration_status"] = (
                        next(iter(interval_statuses))
                        if len(interval_statuses) == 1
                        else "mixed_unverified"
                    )
                if mapping_enabled:
                    result.update(
                        _measurement_end_unix=time.time(),
                        _measurement_duration_sec=SECONDS_PER_MINUTE,
                        _potentially_clipped=potentially_clipped,
                    )
                interval_statuses.clear()
                potentially_clipped = False
                try:
                    result_queue.put_nowait(result)
                except Full:
                    logger.warning("Result queue full; dropping newest measurement.")

                minute_second_idx = 0
                minute_buffer_bands[:] = 0.0
                minute_buffer_total_raw[:] = 0.0
                minute_buffer_total_weighted_a[:] = 0.0
                minute_buffer_total_weighted_c[:] = 0.0

        packet_counter = 0
        window_gains.clear()
        window_modes.clear()
        second_count += 1
        with stat_second.get_lock():
            stat_second.value = second_count

    logger.info("Analyzer stopped.")


# PROCESS 3: PUBLISHER


def publisher_process(
    result_queue,
    gps_array,
    gps_lock,
    gps_last_fix_time,
    plot_seconds,
    stop_event,
):
    """Legacy worker signature; shared last-fix timestamp is retained for compatibility."""
    record_result = None
    record_path = soundscape_path()
    if record_path:

        def mapping_fix():
            # Timestamp and coordinates must belong to the same fix; do not
            # change the shared GPS state or the existing MQTT read path.
            with gps_lock:
                return gps_array[0], gps_array[1], bool(gps_array[2]), gps_last_fix_time.value

        record_result = SoundscapeRecorder(record_path, mapping_fix)
    run_publisher(
        result_queue,
        gps_array,
        gps_lock,
        plot_seconds,
        stop_event,
        mqtt=mqtt,
        host=MQTT_HOST,
        port=MQTT_PORT,
        topic=MQTT_TOPIC,
        get_gps=gps_get,
        plot_result=_plot_result,
        record_result=record_result,
    )


# PLOT


def _plot_result(result, nominal_labels, logger):
    plot_result(result, nominal_labels, logger, SECONDS_PER_MINUTE)


# MAIN


def main():
    mp.set_start_method("spawn")

    logging.basicConfig(level=logging.INFO, format="%(asctime)s - %(levelname)s - %(message)s")
    logger = logging.getLogger(__name__)

    logger.info("=" * 70)
    logger.info("Integrated Noise Monitoring System")
    logger.info(f"Audio  : {UART_PORT} (ESP32-S3 USB CDC)")
    logger.info(f"GPS    : {GPS_PORT} (NEO-7M GPIO UART)" if GPS_ENABLED else "GPS    : DISABLED")
    logger.info(f"Mode   : {DISPLAY_MODE} | Weighting: A + C + Z")
    logger.info(
        f"MIC_REF_AMPL = {MIC_REF_AMPL:.1f}  (sensitivity={MIC_SENSITIVITY}dBFS, bits={MIC_BITS})"
    )
    logger.info("=" * 70)

    gps_array, gps_lock, gps_last_fix_time = make_gps_state()
    raw_queue = mp.Queue(maxsize=RAW_QUEUE_SIZE)
    result_queue = mp.Queue(maxsize=RESULT_QUEUE_SIZE)
    stop_event = mp.Event()

    stat_pkt_received = mp.Value("i", 0)
    stat_pkt_corrupted = mp.Value("i", 0)
    stat_pkt_dropped = mp.Value("i", 0)
    stat_second = mp.Value("i", 0)

    p_gps = mp.Process(
        target=gps_reader_process,
        args=(
            gps_array,
            gps_lock,
            gps_last_fix_time,
            stop_event,
            GPS_UPDATE_INTERVAL_SEC,
            GPS_READ_TIMEOUT_SEC,
        ),
        name="GpsReader",
        daemon=True,
    )
    p_reader = mp.Process(
        target=serial_reader_process,
        args=(raw_queue, stat_pkt_received, stat_pkt_corrupted, stat_pkt_dropped, stop_event),
        name="SerialReader",
        daemon=True,
    )
    p_analyzer = mp.Process(
        target=octave_leq_analyzer_process,
        args=(
            raw_queue,
            result_queue,
            WEIGHTING_A,
            WEIGHTING_C,
            DISPLAY_MODE,
            stat_second,
            stop_event,
        ),
        name="OctaveAnalyzer",
        daemon=True,
    )
    p_publisher = mp.Process(
        target=publisher_process,
        args=(result_queue, gps_array, gps_lock, gps_last_fix_time, PLOT_SECONDS, stop_event),
        name="Publisher",
        daemon=True,
    )

    try:
        p_gps.start()
        time.sleep(0.5)
        p_reader.start()
        time.sleep(0.3)
        p_analyzer.start()
        time.sleep(0.2)
        p_publisher.start()

        logger.info("All processes started. Ctrl+C to stop.")
        logger.info("=" * 70)

        while True:
            time.sleep(1)
            required = [p_reader, p_analyzer, p_publisher]
            if GPS_ENABLED:
                required.append(p_gps)
            for worker in required:
                if not worker.is_alive():
                    logger.error("%s stopped unexpectedly (exit=%s).", worker.name, worker.exitcode)
                    raise RuntimeError("A monitoring worker stopped unexpectedly")
    except KeyboardInterrupt:
        print("\n" + "=" * 70)
        logger.info("Stopping...")
    finally:
        stop_event.set()
        for p in [p_gps, p_reader, p_analyzer, p_publisher]:
            if p.pid is None:
                continue
            p.join(timeout=5)
            if p.is_alive():
                logger.warning(f"{p.name} did not stop — terminating.")
                p.terminate()
                p.join(timeout=5)
                if p.is_alive():
                    logger.error("%s did not exit after termination.", p.name)
        for worker_queue in (raw_queue, result_queue):
            worker_queue.close()
            worker_queue.join_thread()

        logger.info("=== Final Statistics ===")
        logger.info(f"Packets received  : {stat_pkt_received.value}")
        logger.info(f"Packets corrupted : {stat_pkt_corrupted.value}")
        logger.info(f"Packets dropped   : {stat_pkt_dropped.value}")
        total = stat_pkt_received.value + stat_pkt_corrupted.value + stat_pkt_dropped.value
        if total > 0:
            logger.info(f"Success rate      : {stat_pkt_received.value / total * 100:.2f}%")
        logger.info(f"Total seconds     : {stat_second.value}")
        _, _, valid = gps_get(gps_array, gps_lock)
        logger.info("Last GPS fix valid: %s", valid)
        logger.info("=" * 70)


if __name__ == "__main__":
    main()
