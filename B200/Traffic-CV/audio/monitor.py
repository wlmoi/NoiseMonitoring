"""Read calibrated telemetry independently of classification."""

from collections import deque
from datetime import datetime, timezone
import json
import math
import os
import socket
from threading import Event


FIELD = 'leq_total_weighted_a'


def measurement(payload):
    data = json.loads(payload)
    if not isinstance(data, dict):
        raise ValueError('Expected an MQTT JSON object')
    value = data.get(FIELD)
    if type(value) not in (int, float) or not math.isfinite(value):
        raise ValueError('Missing or invalid LAeq')
    return {'time': datetime.now(timezone.utc).isoformat(), 'LAeq': value,
            'device': str(data.get('no_dev', '')), 'mode': data.get('calib_mode')}


def mqtt_snapshot(timeout=3):
    host = os.getenv('NOISE_MQTT_HOST')
    if not host:
        return 'Not configured', []
    import paho.mqtt.client as mqtt

    records = deque(maxlen=100)
    done = Event()
    state = ['No broker connection within timeout']
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    if os.getenv('NOISE_MQTT_USERNAME'):
        client.username_pw_set(os.environ['NOISE_MQTT_USERNAME'], os.getenv('NOISE_MQTT_PASSWORD'))
    tls = os.getenv('NOISE_MQTT_TLS') == '1'
    if tls:
        client.tls_set()

    def connected(client, userdata, flags, reason, properties):
        if reason.is_failure:
            state[0] = f'Broker refused connection ({reason})'
            done.set()
            return
        state[0] = 'Connected; waiting for subscription'
        client.subscribe(os.getenv('NOISE_MQTT_TOPIC', 'kebisingan/alat1'))

    def subscribed(client, userdata, mid, reasons, properties):
        state[0] = 'Connected and subscribed' if not any(r.is_failure for r in reasons) else 'Subscription refused'

    def received(client, userdata, message):
        try:
            records.append(measurement(message.payload))
        except (ValueError, OverflowError):
            return

    client.on_connect, client.on_subscribe, client.on_message = connected, subscribed, received
    try:
        client.connect_async(host, int(os.getenv('NOISE_MQTT_PORT', '8883' if tls else '1883')))
        client.loop_start()
        done.wait(timeout)
    finally:
        client.disconnect()
        client.loop_stop()
    return state[0], list(records)


def pi_status():
    host = os.getenv('NOISE_PI_HOST')
    if not host:
        return 'Not configured'
    try:
        with socket.create_connection((host, int(os.getenv('NOISE_PI_PORT', '22'))), timeout=1):
            return 'TCP endpoint reachable'
    except (OSError, ValueError):
        return 'TCP endpoint unreachable'


def influx_snapshot():
    names = ('URL', 'TOKEN', 'ORG', 'BUCKET')
    config = {key: os.getenv(f'NOISE_INFLUX_{key}') for key in names}
    if not all(config.values()):
        return 'Not configured', []
    query = '''from(bucket: bucket_name)
      |> range(start: -24h)
      |> filter(fn: (r) => r._measurement == measurement_name and r._field == field_name)
      |> group()
      |> sort(columns: ["_time"], desc: true)
      |> limit(n: 500)'''
    parameters = {'bucket_name': config['BUCKET'], 'measurement_name': os.getenv('NOISE_INFLUX_MEASUREMENT', 'mqtt_consumer'),
                  'field_name': os.getenv('NOISE_INFLUX_FIELD', FIELD)}
    try:
        from influxdb_client import InfluxDBClient

        with InfluxDBClient(url=config['URL'], token=config['TOKEN'], org=config['ORG'], timeout=3500) as client:
            tables = client.query_api().query(query, params=parameters)
            rows = []
            for table in tables:
                for record in table.records:
                    value = record.get_value()
                    if type(value) in (int, float) and math.isfinite(value):
                        rows.append({'time': record.get_time().isoformat(), 'LAeq': value,
                                     'device': record.values.get('no_dev', '')})
            return 'Query succeeded', rows
    except Exception as error:
        return f'Query failed ({type(error).__name__})', []
