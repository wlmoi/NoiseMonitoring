"""Run the B200 live camera dashboard on the laptop."""

import argparse
from pathlib import Path
from threading import Event, Thread
from time import monotonic
import webbrowser

import cv2

from camera_agent import Latest, StreamHandler, camera_options, capture, serve


ROOT = Path(__file__).resolve().parent


def near_black(image):
    height, width = image.shape[:2]
    center = image[height // 10:height - height // 10:12, width // 10:width - width // 10:12]
    gray = cv2.cvtColor(center, cv2.COLOR_BGR2GRAY)
    return cv2.countNonZero(cv2.inRange(gray, 0, 12)) >= gray.size * 0.99


def draw_vehicle_tracks(image, tracks):
    height, width = image.shape[:2]
    font, scale = cv2.FONT_HERSHEY_SIMPLEX, 0.55
    for track in tracks:
        x1, y1, x2, y2 = (int(x) for x in track.bbox_xyxy)
        cv2.rectangle(image, (x1, y1), (x2, y2), (223, 231, 87), 2)
        label = f'{track.class_name.replace("_", " ")} #{track.track_id}'
        (label_width, label_height), baseline = cv2.getTextSize(label, font, scale, 1)
        left = max(0, min(x1, width - label_width - 8))
        top = max(0, min(y1 - label_height - baseline - 8, height - label_height - baseline - 8))
        cv2.rectangle(image, (left, top), (left + label_width + 8, top + label_height + baseline + 8),
                      (23, 27, 29), cv2.FILLED)
        cv2.putText(image, label, (left + 4, top + label_height + 4), font, scale,
                    (240, 245, 247), 1, cv2.LINE_AA)


def analyze(args, frames, results, stop):
    from src.capture.video_capture import FramePacket
    from src.pipeline import TrafficPipeline
    import torch

    device = ('0' if torch.cuda.is_available() else 'cpu') if args.device == 'auto' else args.device
    if device != 'cpu' and not torch.cuda.is_available():
        raise RuntimeError('CUDA diminta, tetapi tidak tersedia pada instalasi PyTorch ini.')
    torch.set_num_threads(args.threads)
    cv2.setNumThreads(1)
    pipeline = TrafficPipeline()
    if not pipeline.initialize(weights_path=args.model, device=device, input_size=(args.imgsz, args.imgsz)):
        raise RuntimeError(pipeline.initialization_error)
    pipeline.tracker.live_options = {'device': device, 'conf': args.confidence}
    sequence, dropped, dark_frames = -1, 0, 0
    while not stop.is_set() and not frames.error:
        packet = frames.next(sequence)
        if packet is None:
            continue
        current, captured, image = packet
        if sequence >= 0:
            dropped += current - sequence - 1
        sequence = current
        dark_frames = dark_frames + 1 if near_black(image) else 0
        result = pipeline.process_frame(FramePacket(sequence, captured, image, 'live'))
        detection_ms = round(pipeline.detector.latest_inference_time_ms, 1)
        draw_vehicle_tracks(image, result.tracks)
        ok, jpeg = cv2.imencode('.jpg', image, [cv2.IMWRITE_JPEG_QUALITY, 78])
        if not ok:
            raise RuntimeError('Gagal menyiapkan pratinjau JPEG.')
        counts = {}
        for track in result.tracks:
            counts[track.class_name] = counts.get(track.class_name, 0) + 1
        meta = {'device': 'CPU' if device == 'cpu' else f'CUDA {device}', 'detection_ms': detection_ms,
                'counts': counts, 'dropped': dropped, 'resolution': f'{image.shape[1]} × {image.shape[0]}',
                'dark': dark_frames >= 3,
                'van_supported': pipeline.detector.model_schema == 'b200'}
        results.put((sequence, monotonic(), jpeg.tobytes(), meta))


def main():
    import os

    os.environ.setdefault('YOLO_AUTOINSTALL', 'false')
    os.environ.setdefault('YOLO_CONFIG_DIR', str(ROOT / '.ultralytics'))
    parser = argparse.ArgumentParser(description=__doc__)
    camera_options(parser)
    parser.add_argument('--port', type=int, default=8765)
    parser.add_argument('--pi-port', type=int, help='Local port forwarded by SSH to the Pi camera agent')
    parser.add_argument('--model', type=Path, default=ROOT / 'models/yolo11n.pt')
    parser.add_argument('--imgsz', type=int, choices=(320, 416, 512, 640), default=320)
    parser.add_argument('--device', choices=('auto', 'cpu', '0'), default='auto')
    parser.add_argument('--threads', type=int, default=4)
    parser.add_argument('--confidence', type=float, default=0.35)
    parser.add_argument('--open', action='store_true')
    args = parser.parse_args()
    if (min(args.width, args.height, args.fps, args.threads) < 1 or args.camera < 0
            or not 0.1 <= args.confidence <= 1 or not 1 <= args.port <= 65535
            or (args.pi_port is not None and not 1 <= args.pi_port <= 65535)):
        parser.error('Invalid camera, port or inference configuration')
    if not args.model.is_file():
        parser.error(f'Checkpoint unavailable: {args.model}')
    source = f'http://127.0.0.1:{args.pi_port}/stream' if args.pi_port else args.camera
    label = 'Kamera Raspberry Pi · SSH' if args.pi_port else f'Kamera laptop · indeks {args.camera}'
    frames, results, stop = Latest(), Latest(), Event()

    def worker():
        try:
            analyze(args, frames, results, stop)
        except Exception as error:
            results.fail(error)
            print(f'Deteksi berhenti: {error}', flush=True)

    class Handler(StreamHandler):
        def do_GET(self):
            if self.path == '/':
                self.send_data((ROOT / 'live.html').read_bytes(), 'text/html; charset=utf-8')
            elif self.path == '/stream':
                self.stream(results)
            elif self.path == '/status':
                latest = results.item
                error = frames.error or results.error
                age = monotonic() - latest[1] if latest else None
                state = ('error' if error else 'waiting' if age is None else 'stale' if age > 3 else
                         'dark' if latest[3]['dark'] else 'live')
                visible = state in {'live', 'dark'}
                payload = {'state': state, 'error': error, 'source': label, 'model': args.model.stem,
                           'imgsz': args.imgsz, 'input_fps': frames.fps() if not error else None,
                           'analysis_fps': results.fps() if visible else None}
                if visible:
                    payload.update(latest[3])
                self.send_json(payload)
            else:
                self.send_error(404)

    Thread(target=capture, args=(source, args, frames, stop), daemon=True).start()
    Thread(target=worker, daemon=True).start()
    if args.open:
        from threading import Timer

        Timer(0.8, webbrowser.open, args=(f'http://127.0.0.1:{args.port}',)).start()
    serve(Handler, args.port, stop)


if __name__ == '__main__':
    main()
