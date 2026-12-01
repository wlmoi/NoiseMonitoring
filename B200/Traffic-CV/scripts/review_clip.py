"""Review actual vehicle tracks in a local clip with the Traffic Live model and tracker."""

from __future__ import annotations

import argparse
from collections import Counter
import csv
from hashlib import file_digest
import json
from math import isfinite
import os
from pathlib import Path
from statistics import median
import sys
from time import perf_counter

import cv2
import numpy as np


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))


def options():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('clip', type=Path, help='A locally available video file, for example MP4')
    parser.add_argument('--start', type=float, default=0, help='Start offset in seconds')
    parser.add_argument('--seconds', type=float, default=180, help='Maximum source duration in seconds')
    parser.add_argument('--sample-fps', type=float, help='Process at most this many source frames per second')
    parser.add_argument('--model', type=Path, default=ROOT / 'models/yolo11n.pt')
    parser.add_argument('--imgsz', type=int, choices=(320, 416, 512, 640), default=320)
    parser.add_argument('--confidence', type=float, default=0.35)
    parser.add_argument('--threads', type=int, default=4)
    parser.add_argument('--device', choices=('cpu', '0'), default='cpu')
    parser.add_argument('--output', type=Path, required=True, help='New directory for the CSV and JSON report')
    parser.add_argument('--snapshots-every', type=float, help='Save an annotated JPEG every N source seconds')
    parser.add_argument('--source-reference', help='Optional provenance link to record in the report')
    args = parser.parse_args()
    if not args.clip.is_file() or not args.model.is_file():
        parser.error('The local video and checkpoint must both exist.')
    rates = [rate for rate in (args.seconds, args.sample_fps, args.snapshots_every) if rate is not None]
    if (not all(isfinite(rate) and rate > 0 for rate in rates) or not isfinite(args.start) or args.start < 0
            or not 0.1 <= args.confidence <= 1 or not 1 <= args.threads <= 32):
        parser.error('Invalid duration, start offset, confidence or thread count.')
    return args


def check_clip(args):
    os.environ.setdefault('YOLO_AUTOINSTALL', 'false')
    os.environ.setdefault('YOLO_CONFIG_DIR', str(ROOT / '.ultralytics'))
    os.environ.setdefault('MPLCONFIGDIR', str(ROOT / '.matplotlib'))
    import torch

    from app import draw_vehicle_tracks, near_black
    from src.capture.video_capture import FramePacket
    from src.pipeline import TrafficPipeline

    if args.device != 'cpu' and not torch.cuda.is_available():
        raise RuntimeError('CUDA is unavailable in this PyTorch installation.')
    torch.set_num_threads(args.threads)
    cv2.setNumThreads(1)
    cap = cv2.VideoCapture(str(args.clip))
    try:
        if not cap.isOpened():
            raise ValueError(f'Could not open video: {args.clip}')
        source_fps = cap.get(cv2.CAP_PROP_FPS)
        if not isfinite(source_fps) or source_fps <= 0:
            raise ValueError('The decoder did not report a usable source frame rate.')
        if args.start > 0 and not cap.set(cv2.CAP_PROP_POS_MSEC, args.start * 1000):
            raise ValueError('The decoder could not seek to the requested start.')
        pipeline = TrafficPipeline(record_intervals=False)
        if not pipeline.initialize(weights_path=args.model.resolve(), device=args.device,
                                   input_size=(args.imgsz, args.imgsz)):
            raise RuntimeError(pipeline.initialization_error)
        pipeline.tracker.live_options = {'device': args.device, 'conf': args.confidence}
        args.output.mkdir(parents=True, exist_ok=False)
        if args.snapshots_every is not None:
            (args.output / 'snapshots').mkdir()
        cadence = min(args.sample_fps or source_fps, source_fps)
        times, counts, frames_with, track_classes, track_updates = [], Counter(), Counter(), {}, Counter()
        frame_count = dark_count = frames_with_tracks = consumed = 0
        first_time = last_time = None
        read_from = perf_counter()
        start_frame = int(cap.get(cv2.CAP_PROP_POS_FRAMES))
        timestamp_mode = 'decoder_media_timestamp'
        reached_end = False
        with (args.output / 'frames.csv').open('w', newline='', encoding='utf-8') as frames_file, \
             (args.output / 'tracks.csv').open('w', newline='', encoding='utf-8') as tracks_file:
            frames = csv.writer(frames_file)
            tracks = csv.writer(tracks_file)
            frames.writerow(['time_s', 'source_frame', 'track_count', 'almost_black', 'detect_track_ms'])
            tracks.writerow(['time_s', 'source_frame', 'track_id', 'voted_class', 'latest_observation_class_id',
                             'latest_observation_score', 'x1', 'y1', 'x2', 'y2'])
            next_sample = next_snapshot = args.start
            previous_timestamp = None
            while True:
                if not cap.grab():
                    break
                source_index = int(cap.get(cv2.CAP_PROP_POS_FRAMES)) - 1
                if source_index < 0:
                    source_index = start_frame + consumed
                consumed += 1
                timestamp = cap.get(cv2.CAP_PROP_POS_MSEC) / 1000
                if (not isfinite(timestamp) or timestamp < 0
                        or (previous_timestamp is not None and timestamp <= previous_timestamp)):
                    timestamp_mode = 'nominal_fps_fallback'
                if timestamp_mode == 'nominal_fps_fallback':
                    timestamp = source_index / source_fps
                previous_timestamp = timestamp
                if timestamp >= args.start + args.seconds:
                    reached_end = True
                    break
                if timestamp + 1e-6 < args.start or (args.sample_fps is not None and timestamp + 1e-6 < next_sample):
                    continue
                next_sample += 1 / cadence
                if next_sample <= timestamp:
                    next_sample = timestamp + 1 / cadence
                ok, frame = cap.retrieve()
                if not ok or frame is None:
                    raise RuntimeError(f'Could not decode source frame {source_index}.')
                frame_count += 1
                first_time = timestamp if first_time is None else first_time
                last_time = timestamp
                dark = near_black(frame)
                dark_count += dark
                report = pipeline.process_frame(FramePacket(source_index, timestamp, frame, 'clip'))
                if args.snapshots_every is not None and timestamp + 1e-6 >= next_snapshot:
                    draw_vehicle_tracks(frame, report.tracks)
                    filename = args.output / 'snapshots' / f'{timestamp:09.3f}s.jpg'
                    ok, encoded = cv2.imencode('.jpg', frame)
                    if not ok:
                        raise RuntimeError(f'Could not encode snapshot at {timestamp:.3f}s.')
                    filename.write_bytes(encoded.tobytes())
                    next_snapshot = args.start + (int((timestamp - args.start + 1e-6) / args.snapshots_every) + 1) * args.snapshots_every
                elapsed = pipeline.detector.latest_inference_time_ms
                times.append(elapsed)
                frames_with_tracks += bool(report.tracks)
                frame_classes = set()
                for track in report.tracks:
                    name = track.class_name
                    counts[name] += 1
                    frame_classes.add(name)
                    track_classes[track.track_id] = name
                    track_updates[track.track_id] += 1
                    seen_class, score = track.class_history[-1]
                    tracks.writerow([f'{timestamp:.3f}', source_index, track.track_id, name, seen_class,
                                     f'{score:.4f}', *(round(float(x), 2) for x in track.bbox_xyxy)])
                frames_with.update(frame_classes)
                frames.writerow([f'{timestamp:.3f}', source_index, len(report.tracks), int(dark), f'{elapsed:.2f}'])
                if frame_count % 120 == 0:
                    print(f'{frame_count} analyzed frames; latest at {timestamp:.1f}s; '
                          f'{len(track_updates)} distinct tracker IDs', flush=True)
        wall_time = perf_counter() - read_from
        if not frame_count:
            raise ValueError('The requested interval contained no decodable frames.')
        with args.clip.open('rb') as source_file:
            clip_hash = file_digest(source_file, 'sha256').hexdigest()
        summary = {
            'source_reference': args.source_reference,
            'file': args.clip.name,
            'file_sha256': clip_hash,
            'requested_start_s': args.start, 'requested_duration_s': args.seconds,
            'first_analyzed_time_s': round(first_time, 3), 'last_analyzed_time_s': round(last_time, 3),
            'stop_reason': 'requested_end' if reached_end else 'decoder_end_of_file',
            'source_nominal_fps': source_fps, 'sampling_target_fps': args.sample_fps,
            'timestamp_mode': timestamp_mode, 'analyzed_frames': frame_count, 'almost_black_frames': dark_count,
            'frames_with_any_vehicle_track': frames_with_tracks,
            'frames_by_track_class': dict(frames_with), 'track_observations_by_class': dict(counts),
            'distinct_tracker_ids_by_last_voted_class': dict(Counter(track_classes.values())),
            'tracker_ids_seen_on_two_or_more_analyzed_frames': sum(n > 1 for n in track_updates.values()),
            'checkpoint': args.model.name, 'checkpoint_schema': pipeline.detector.model_schema,
            'imgsz': args.imgsz, 'confidence_threshold': args.confidence, 'device': args.device,
            'median_detection_tracking_ms': round(median(times), 2),
            'p95_detection_tracking_ms': round(float(np.percentile(times, 95)), 2),
            'wall_time_s_after_model_load': round(wall_time, 2),
            'offline_analysis_fps': round(frame_count / wall_time, 2),
            'ground_truth': 'none; tracker IDs and scores do not measure accuracy or traffic volume',
        }
        encoded = json.dumps(summary, ensure_ascii=False, indent=2, allow_nan=False)
        (args.output / 'summary.json').write_text(encoded + '\n', encoding='utf-8')
        print(encoded, flush=True)
    finally:
        cap.release()


if __name__ == '__main__':
    try:
        check_clip(options())
    except (OSError, RuntimeError, ValueError, cv2.error) as error:
        raise SystemExit(f'Clip review failed: {error}') from error
