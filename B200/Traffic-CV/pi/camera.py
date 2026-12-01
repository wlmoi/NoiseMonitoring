"""Auto-discover a local camera and serve on-device vehicle detections on loopback."""
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import logging
from pathlib import Path
import sys
from threading import Condition, Event, Thread
from time import monotonic

import cv2

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'dashboard'))
from vision import Detector, annotate

LOG = logging.getLogger('b200.camera')


@contextmanager
def open_camera():
    # Only probe USB capture devices. Other Pi /dev/video nodes include codecs.
    for node in sorted(Path('/sys/class/video4linux').glob('video*')):
        if '/usb' not in str((node / 'device').resolve()):
            continue
        device = '/dev/' + node.name
        cap = cv2.VideoCapture(device, cv2.CAP_V4L2)
        try:
            cap.set(cv2.CAP_PROP_FRAME_WIDTH, 640)
            cap.set(cv2.CAP_PROP_FRAME_HEIGHT, 480)
            cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)
            ok, frame = cap.read() if cap.isOpened() else (False, None)
            if ok and frame is not None:
                yield device, frame, cap.read
                return
        finally:
            cap.release()

    from picamera2 import Picamera2
    for info in Picamera2.global_camera_info():
        if 'usb' in info.get('Id', '').lower():
            continue
        cam = Picamera2(info['Num'])
        try:
            cam.configure(cam.create_video_configuration(main={'size': (640, 480), 'format': 'RGB888'}))
            cam.start()
            first = cam.capture_array()
            if first is not None:
                # Picamera2's RGB888 buffers are BGR in byte order for OpenCV.
                yield info['Model'], first, lambda: (True, cam.capture_array())
                return
        finally:
            cam.close()
    raise OSError('Menunggu kamera USB UVC atau CSI.')


class Feed:
    def __init__(self):
        self.condition = Condition()
        self.sequence = 0
        self.jpeg = None
        self.status = {'state': 'starting'}

    def publish(self, status, jpeg=None):
        with self.condition:
            self.status, self.jpeg = status, jpeg
            self.sequence += 1
            self.condition.notify_all()


def run_camera(feed, stop, detector, discover=open_camera, retry_seconds=3):
    while not stop.is_set():
        try:
            with discover() as (name, frame, read):
                LOG.info('Camera connected: %s', name)
                while not stop.is_set():
                    start = monotonic()
                    objects = detector.predict(frame)
                    ok, jpeg = cv2.imencode('.jpg', annotate(frame, objects), [cv2.IMWRITE_JPEG_QUALITY, 75])
                    if not ok:
                        raise OSError('JPEG encoding failed')
                    feed.publish({'state':'running', 'camera':name, 'objects':objects,
                                  'processing_ms':round((monotonic()-start)*1000,1)}, jpeg.tobytes())
                    ok, frame = read()
                    if not ok or frame is None:
                        raise OSError('Kamera terputus.')
        except (RuntimeError, OSError, cv2.error) as error:
            LOG.warning('%s', error)
            feed.publish({'state':'waiting', 'detail':str(error)})
            stop.wait(retry_seconds)


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        feed = self.server.feed
        if self.path == '/status':
            with feed.condition:
                body = json.dumps(feed.status).encode()
            self.send_response(200)
            self.send_header('Content-Type','application/json')
            self.send_header('Content-Length',str(len(body)))
            self.send_header('Cache-Control','no-store')
            self.end_headers()
            self.wfile.write(body)
        elif self.path in ('/', '/stream'):
            self.send_response(200)
            self.send_header('Content-Type','multipart/x-mixed-replace; boundary=frame')
            self.send_header('Cache-Control','no-store')
            self.end_headers()
            self.connection.settimeout(10)
            seq = -1
            try:
                while not self.server.stop.is_set():
                    with feed.condition:
                        if not feed.condition.wait_for(lambda: feed.sequence != seq and feed.jpeg is not None, 10):
                            return
                        seq, jpeg = feed.sequence, feed.jpeg
                    self.wfile.write(f'--frame\r\nContent-Type: image/jpeg\r\nContent-Length: {len(jpeg)}\r\n\r\n'.encode())
                    self.wfile.write(jpeg + b'\r\n')
            except OSError:
                return
        else:
            self.send_error(404)


def main():
    logging.basicConfig(level=logging.INFO)
    detector = Detector()
    feed, stop = Feed(), Event()
    with ThreadingHTTPServer(('127.0.0.1', 8766), Handler) as server:
        server.feed, server.stop = feed, stop
        Thread(target=server.serve_forever, daemon=True).start()
        try:
            run_camera(feed, stop, detector)
        finally:
            stop.set()
            server.shutdown()


if __name__ == '__main__':
    main()
