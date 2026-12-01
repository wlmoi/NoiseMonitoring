"""Run from the dashboard directory with python evaluate_clips.py."""
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

import cv2
from imageio_ffmpeg import get_ffmpeg_exe
import numpy as np

from sound_events import SAMPLE_RATE, classify, decode_audio, load_model
from vision import DEFAULT_CONF, MODEL, Detector, annotate

ROOT = Path(__file__).resolve().parent
DATA = ROOT / 'validation'


def iou(a, b):
    overlap = max(0, min(a[2], b[2]) - max(a[0], b[0])) * max(0, min(a[3], b[3]) - max(a[1], b[1]))
    union = (a[2]-a[0])*(a[3]-a[1]) + (b[2]-b[0])*(b[3]-b[1]) - overlap
    return overlap / union if union else 0.


def evaluate_frame(predictions, refs, roi):
    remaining = list(refs)
    counts = Counter(tp=0, fp=0, fn=0)
    for row in sorted(predictions, key=lambda r: -r['score']):
        x1, y1, x2, y2 = row['box']
        cx, cy = (x1+x2)/2, (y1+y2)/2
        if not (roi[0] <= cx <= roi[2] and roi[1] <= cy <= roi[3] and x2-x1 >= 32 and y2-y1 >= 20):
            continue
        candidates = [(iou(row['box'], r[1:]), j) for j, r in enumerate(remaining) if row['class'] == r[0]]
        overlap, index = max(candidates, default=(0, -1))
        if overlap >= 0.5:
            counts['tp'] += 1
            remaining.pop(index)
        else:
            counts['fp'] += 1
    counts['fn'] = len(remaining)
    return counts


def run_clip(slug, reference, detector, yamnet, tmp):
    path = DATA / f'{slug}.mp4'
    raw = path.read_bytes()
    samples = decode_audio(raw, limit_seconds=30)
    if len(samples) != 30 * SAMPLE_RATE or not np.any(samples):
        raise ValueError(f'{slug}: expected 30 seconds of non-silent audio')
    events, peaks = classify(samples, *yamnet)
    cap = cv2.VideoCapture(str(path))
    fps = cap.get(cv2.CAP_PROP_FPS)
    w, h = (int(cap.get(p)) for p in (cv2.CAP_PROP_FRAME_WIDTH, cv2.CAP_PROP_FRAME_HEIGHT))
    if (fps, w, h) != (10, 640, 360):
        cap.release()
        raise ValueError(f'{slug}: video format differs from reference coordinates')
    bare = Path(tmp) / f'{slug}.avi'
    writer = cv2.VideoWriter(str(bare), cv2.VideoWriter_fourcc(*'MJPG'), fps, (w,h))
    if not writer.isOpened():
        cap.release()
        raise RuntimeError('Failed to open intermediate video writer')
    timeline, reviewed = [], {}
    counts, totals = Counter(), Counter(tp=0, fp=0, fn=0)
    try:
        while True:
            ok, frame = cap.read()
            if not ok:
                break
            i = len(timeline)
            objects = detector.predict(frame)
            counts.update(d['class'] for d in objects)
            timeline.append({'time_s': i / fps, 'objects': objects})
            writer.write(annotate(frame, objects))
            second = str(i // 10)
            if i % 10 == 0 and second in reference['frames']:
                reviewed[second] = dict(evaluate_frame(objects, reference['frames'][second], reference['roi']))
                totals.update(reviewed[second])
    finally:
        writer.release()
        cap.release()
    if len(timeline) != 300 or reviewed.keys() != reference['frames'].keys():
        raise ValueError(f'{slug}: incomplete video evaluation')
    dest = Path(tmp) / f'{slug}-review.mp4'
    subprocess.run([get_ffmpeg_exe(), '-v', 'error', '-y', '-i', str(bare), '-i', str(path),
                    '-map','0:v:0','-map','1:a:0','-c:v','libx264','-pix_fmt','yuv420p',
                    '-c:a','copy','-t','30','-movflags','+faststart',str(dest)], check=True)
    dest.replace(DATA / dest.name)
    return {'sha256':sha256(raw).hexdigest(), 'frames':len(timeline), 'audio_samples':len(samples),
            'observations':dict(counts), 'reviewed':reviewed, 'counts':dict(totals),
            'sound_peaks':peaks, 'sound_events':events, 'timeline':timeline}


def main():
    references = json.loads((DATA/'reference.json').read_text())
    detector = Detector()
    yamnet = load_model(MODEL.parent / 'yamnet.tflite')
    with TemporaryDirectory(dir=DATA) as tmp:
        report = {'confidence': DEFAULT_CONF, 'iou':0.5, 'model_sha256':sha256(MODEL.read_bytes()).hexdigest(),
                  'clips':{}}
        for slug, reference in references.items():
            print(f'Processing {slug}', flush=True)
            report['clips'][slug] = run_clip(slug, reference, detector, yamnet, tmp)
        target = Path(tmp) / 'results.json'
        target.write_text(json.dumps(report, ensure_ascii=False, separators=(',',':')), encoding='utf-8')
        target.replace(DATA / target.name)


if __name__ == '__main__':
    main()
