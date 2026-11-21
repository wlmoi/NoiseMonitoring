"""
B200-Traffic-CV — MQTT Publisher Integration

Publishes structured 60-second traffic records to an MQTT broker.
Provides robust graceful degradation when broker is offline or unreachable.
"""
from __future__ import annotations

import logging
from typing import Optional

from src.aggregation.aggregator import TrafficRecord

logger = logging.getLogger(__name__)


class MQTTPublisher:
    """MQTT publisher for B200 telemetry integration."""

    def __init__(
        self,
        broker_host: str = "localhost",
        broker_port: int = 1883,
        topic: str = "b200/traffic/NODE_01",
        client_id: str = "b200_cv_publisher",
        username: Optional[str] = None,
        password: Optional[str] = None,
        enabled: bool = False,
        keepalive: int = 60,
    ) -> None:
        self.broker_host = broker_host
        self.broker_port = broker_port
        self.topic = topic
        self.client_id = client_id
        self.enabled = enabled
        self.keepalive = keepalive
        self._client = None
        self._connected = False

        if self.enabled:
            self._init_client(username, password)

    def _init_client(self, username: Optional[str], password: Optional[str]) -> None:
        """Initialize paho-mqtt client if library is available."""
        try:
            import paho.mqtt.client as mqtt
            self._client = mqtt.Client(client_id=self.client_id)
            if username and password:
                self._client.username_pw_set(username, password)

            def on_connect(client, userdata, flags, rc):
                if rc == 0:
                    logger.info("Connected to MQTT broker at %s:%d", self.broker_host, self.broker_port)
                    self._connected = True
                else:
                    logger.warning("Failed to connect to MQTT broker, return code: %d", rc)
                    self._connected = False

            def on_disconnect(client, userdata, rc):
                self._connected = False
                if rc != 0:
                    logger.warning("Unexpected MQTT broker disconnection (code %d)", rc)

            self._client.on_connect = on_connect
            self._client.on_disconnect = on_disconnect
            self._client.connect_async(self.broker_host, self.broker_port, self.keepalive)
            self._client.loop_start()
        except ImportError:
            logger.warning("paho-mqtt not installed; MQTT publisher will run in dummy mode")
            self.enabled = False
        except Exception as exc:
            logger.warning("Could not initialize MQTT connection: %s", exc)
            self._connected = False

    def publish(self, record: TrafficRecord, topic_override: Optional[str] = None) -> bool:
        """
        Publish a TrafficRecord JSON payload to MQTT.

        Returns True on success, False if disabled or offline.
        """
        if not self.enabled or self._client is None:
            return False

        target_topic = topic_override or self.topic
        payload = record.to_json()
        try:
            info = self._client.publish(target_topic, payload, qos=1)
            info.wait_for_publish(timeout=1.0)
            logger.debug("Published traffic record to %s", target_topic)
            return True
        except Exception as exc:
            logger.warning("MQTT publish failed to %s: %s", target_topic, exc)
            return False

    def close(self) -> None:
        """Disconnect and stop background loop."""
        if self._client is not None:
            try:
                self._client.loop_stop()
                self._client.disconnect()
            except Exception:
                pass
            self._client = None
            self._connected = False
