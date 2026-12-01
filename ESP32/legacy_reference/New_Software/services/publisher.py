"""MQTT/plot lifecycle for the existing result stream."""

import json
import logging
from queue import Empty
import time

from config.telemetry import NOMINAL_LABELS
from services.telemetry import build_payload


def run_publisher(
    result_queue,
    gps_array,
    gps_lock,
    plot_seconds,
    stop_event,
    *,
    mqtt,
    host,
    port,
    topic,
    get_gps,
    plot_result,
    record_result=None,
):
    """Keep QoS, initial-connect policy and plotting schedule; close resources on exit."""
    logging.basicConfig(level=logging.INFO, format="%(asctime)s [Publisher] %(message)s")
    logger = logging.getLogger("publisher")
    logger.info("Publisher started | plot at seconds: %s", plot_seconds)
    client = None
    publish_ready = False
    plotted_seconds = set()
    plot_seconds_set = set(plot_seconds)
    try:
        try:
            # No callbacks are registered. Select the supported API to avoid a
            # deprecation warning on Paho 2.x while retaining Paho 1.x support.
            if hasattr(mqtt, "CallbackAPIVersion"):
                client = mqtt.Client(callback_api_version=mqtt.CallbackAPIVersion.VERSION2)
            else:
                client = mqtt.Client()
            client.connect(host, port, 60)
            client.loop_start()
            publish_ready = True
            logger.info("MQTT network loop started.")
        except Exception as error:
            logger.error(
                "MQTT connection failed (%s). Check the broker connection.", type(error).__name__
            )

        while not stop_event.is_set():
            try:
                result = result_queue.get(timeout=1.0)
            except Empty:
                continue
            lat, lon, gps_valid = get_gps(gps_array, gps_lock)
            if not gps_valid and int(time.time()) % 30 == 0:
                logger.warning("No valid GPS fix yet.")
            try:
                payload = build_payload(result, lat, lon, gps_valid)
                # Validate before logging/plotting, without exposing bad values.
                ts, label, mode = result["timestamp"], result["label"], result["display_mode"]
                gain = float(result["gain"])
                body = json.dumps(payload, allow_nan=False)
            except (KeyError, ValueError, TypeError, OverflowError) as error:
                logger.error("Result rejected (%s). Check measurement input.", type(error).__name__)
                continue

            unit = "minute" if mode == "minute" else "second"
            if record_result is not None:
                try:
                    record_result(result, payload)
                except Exception as error:
                    logger.warning("Mapping record could not be saved (%s).", type(error).__name__)
            fix = "GPS fix available" if gps_valid else "no GPS fix"
            logger.info(
                "[%s] %s: LZeq=%.1fdBZ  LAeq=%.1fdBA  LCeq=%.1fdBC  "
                "(%s)  batt=%.1f%%  gain=%.3f  %s %s",
                ts,
                label,
                payload["leq_total"],
                payload["leq_total_weighted_a"],
                payload["leq_total_weighted_c"],
                unit,
                payload["batt"],
                gain,
                fix,
                mode,
            )
            sec = result["second"]
            if sec in plot_seconds_set and sec not in plotted_seconds:
                plot_result(result, NOMINAL_LABELS, logger)
                plotted_seconds.add(sec)
            if publish_ready:
                try:
                    info = client.publish(topic, body, qos=1)
                    if info.rc != mqtt.MQTT_ERR_SUCCESS:
                        logger.warning("MQTT publish not accepted (status=%s).", info.rc)
                except Exception as error:
                    logger.error("MQTT publish failed (%s).", type(error).__name__)
    except Exception as error:
        logger.error("Publisher failed unexpectedly (%s).", type(error).__name__)
        raise RuntimeError("Publisher failed unexpectedly") from None
    finally:
        if client is not None:
            for cleanup in (client.loop_stop, client.disconnect):
                try:
                    cleanup()
                except Exception as error:
                    logger.warning("MQTT cleanup failed (%s).", type(error).__name__)
        logger.info("Publisher stopped.")
