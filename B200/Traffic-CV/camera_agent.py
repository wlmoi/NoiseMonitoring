"""Capture a real USB camera and serve the latest JPEG over a loopback SSH tunnel."""

import argparse
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import sys
from threading import Condition, Event, Thread
from time import monotonic

import cv2


class Latest:
    def __init__(self):
        self.condition = Condition()
        self.item = None
        self.times = deque(maxlen=240)
        self.error = None

    def put(self, packet):
        with self.condition:
            self.item = packet
            self.times.append(monotonic())
            self.condition.notify_all()

    def fail(self, error):
        with self.condition:
            self.error = str(error)
            self.condition.notify_all()

    def next(self, after):
        with self.condition:
            self.condition.wait_for(lambda: self.error or (self.item and self.item[0] > after), 0.7)
            return self.item if not self.error and self.item and self.item[0] > after else None

    def fps(self):
        with self.condition:
            now = monotonic()
            times = [stamp for stamp in self.times if now - stamp <= 3]
        return round((len(times) - 1) / (times[-1] - times[0]), 1) if len(times) > 1 else None


def capture(source, config, output, stop, *, jpeg=False):
    camera = cv2.VideoCapture()
    try:
        if isinstance(source, int):
            backends = {'dshow': cv2.CAP_DSHOW, 'msmf': cv2.CAP_MSMF, 'v4l2': cv2.CAP_V4L2}
            candidates = ([config.backend] if config.backend != 'auto' else
                          ['dshow', 'msmf'] if sys.platform == 'win32' else ['v4l2'])
            first_frame = None
            for backend in candidates:
                if not camera.open(source, backends[backend]):
                    continue
                pixel_format = config.pixel_format
                if pixel_format == 'auto' and backend == 'v4l2':
                    pixel_format = 'mjpg'
                if pixel_format != 'auto':
                    camera.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*pixel_format.upper()))
                camera.set(cv2.CAP_PROP_FRAME_WIDTH, config.width)
                camera.set(cv2.CAP_PROP_FRAME_HEIGHT, config.height)
                camera.set(cv2.CAP_PROP_FPS, config.fps)
                camera.set(cv2.CAP_PROP_BUFFERSIZE, 1)
                ok, first_frame = camera.read()
                if ok and first_frame is not None:
                    print(f'Kamera {source}: {camera.getBackendName()}, {first_frame.shape[1]}×{first_frame.shape[0]}', flush=True)
                    break
                first_frame = None
                camera.release()
            opened = first_frame is not None
        else:
            first_frame = None
            opened = camera.open(source, cv2.CAP_FFMPEG, [cv2.CAP_PROP_OPEN_TIMEOUT_MSEC, 5000,
                                                        cv2.CAP_PROP_READ_TIMEOUT_MSEC, 3500])
        if not opened:
            raise RuntimeError('Kamera tidak bisa dibuka. Periksa perangkat, indeks, izin kamera, atau terowongan SSH.')
        sequence = 0
        while not stop.is_set():
            if first_frame is not None:
                ok, frame = True, first_frame
                first_frame = None
            else:
                ok, frame = camera.read()
            if not ok or frame is None:
                raise RuntimeError('Aliran kamera terputus. Periksa koneksi lalu jalankan kembali.')
            stamp = monotonic()
            if jpeg:
                ok, encoded = cv2.imencode('.jpg', frame, [cv2.IMWRITE_JPEG_QUALITY, 72])
                if not ok:
                    raise RuntimeError('Kamera gagal menghasilkan JPEG.')
                frame = encoded.tobytes()
            output.put((sequence, stamp, frame))
            sequence += 1
    except (RuntimeError, cv2.error) as error:
        output.fail(error)
        print(error, file=sys.stderr, flush=True)
    finally:
        camera.release()


class StreamHandler(BaseHTTPRequestHandler):
    def send_data(self, data, content_type, status=200):
        self.send_response(status)
        self.send_header('Content-Type', content_type)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(data)

    def send_json(self, data, status=200):
        self.send_data(json.dumps(data).encode(), 'application/json', status)

    def stream(self, frames):
        initial = frames.next(-1)
        if initial is None:
            self.send_json({'error': frames.error or 'Menunggu kamera'}, 503)
            return
        self.send_response(200)
        self.send_header('Content-Type', 'multipart/x-mixed-replace; boundary=frame')
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.connection.settimeout(5)
        sequence = -1
        while not self.server.stop.is_set() and not frames.error:
            packet = frames.next(sequence)
            if packet is None:
                continue
            sequence, _, data = packet[:3]
            header = f'--frame\r\nContent-Type: image/jpeg\r\nContent-Length: {len(data)}\r\n\r\n'.encode()
            try:
                self.wfile.write(header + data + b'\r\n')
            except OSError:
                return

    def log_message(self, *args):
        return


def camera_options(parser):
    parser.add_argument('--camera', type=int, default=0)
    parser.add_argument('--width', type=int, default=640)
    parser.add_argument('--height', type=int, default=480)
    parser.add_argument('--fps', type=int, default=30, help='Requested camera mode, not a measured result')
    parser.add_argument('--backend', choices=('auto', 'dshow', 'msmf', 'v4l2'), default='auto')
    parser.add_argument('--pixel-format', choices=('auto', 'mjpg', 'yuy2'), default='auto')


def serve(handler, port, stop):
    with ThreadingHTTPServer(('127.0.0.1', port), handler) as server:
        server.stop = stop
        print(f'http://127.0.0.1:{port}', flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            stop.set()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    camera_options(parser)
    parser.add_argument('--port', type=int, default=8766)
    args = parser.parse_args()
    if min(args.width, args.height, args.fps) < 1 or args.camera < 0:
        parser.error('Invalid camera settings')
    frames, stop = Latest(), Event()

    class Handler(StreamHandler):
        def do_GET(self):
            if self.path == '/stream':
                self.stream(frames)
            elif self.path == '/status':
                self.send_json({'fps': frames.fps(), 'error': frames.error})
            else:
                self.send_error(404)

    Thread(target=capture, args=(args.camera, args, frames, stop), kwargs={'jpeg': True}, daemon=True).start()
    serve(Handler, args.port, stop)


if __name__ == '__main__':
    main()
