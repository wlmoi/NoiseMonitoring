"""Vehicle inference shared by the photo tool, clip evaluation and Pi camera."""
from pathlib import Path
from threading import Lock

import cv2
import numpy as np
import onnxruntime as ort

MODEL = Path(__file__).resolve().parent.parent / 'models' / 'yolo11n.onnx'
LABELS = {2: 'car', 3: 'motorcycle', 5: 'bus', 7: 'truck'}
NAMES = {'car': 'Mobil', 'motorcycle': 'Sepeda motor', 'bus': 'Bus', 'truck': 'Truk'}
COLORS = {'car': (155, 233, 72), 'motorcycle': (66, 211, 255),
          'bus': (255, 185, 95), 'truck': (220, 116, 239)}
DEFAULT_CONF = 0.35


class Detector:
    def __init__(self):
        options = ort.SessionOptions()
        options.intra_op_num_threads = 2
        options.inter_op_num_threads = 1
        self.net = ort.InferenceSession(str(MODEL), sess_options=options, providers=['CPUExecutionProvider'])
        self.input = self.net.get_inputs()[0]
        self.lock = Lock()

    def predict(self, frame, confidence=DEFAULT_CONF):
        """Return class, score and xyxy pixel bounds in the original BGR frame."""
        h, w = frame.shape[:2]
        size = self.input.shape[-1]
        ratio = min(size / w, size / h)
        rw, rh = max(1, round(w * ratio)), max(1, round(h * ratio))
        left, top = (size - rw) // 2, (size - rh) // 2
        canvas = np.full((size, size, 3), 114, dtype=np.uint8)
        canvas[top:top + rh, left:left + rw] = cv2.resize(frame, (rw, rh))
        blob = cv2.dnn.blobFromImage(canvas, 1 / 255, swapRB=True)
        with self.lock:
            output = self.net.run(None, {self.input.name: blob})[0][0].T
        scores = output[:, 4:]
        classes = scores.argmax(axis=1)
        best = scores.max(axis=1)
        detections = []
        for class_id, label in LABELS.items():
            indices = np.flatnonzero((classes == class_id) & (best >= confidence))
            if indices.size == 0:
                continue
            boxes = output[indices, :4].copy()
            boxes[:, :2] -= boxes[:, 2:] / 2
            kept = cv2.dnn.NMSBoxes(boxes.tolist(), best[indices].tolist(), 0., 0.7)
            for j in np.asarray(kept).flatten():
                x, y, bw, bh = boxes[j]
                xyxy = np.array([(x-left)*w/rw, (y-top)*h/rh, (x+bw-left)*w/rw, (y+bh-top)*h/rh])
                bounds = np.clip(xyxy.round(), 0, [w, h, w, h]).astype(int).tolist()
                if bounds[2] > bounds[0] and bounds[3] > bounds[1]:
                    detections.append({'class': label, 'score': float(best[indices[j]]), 'box': bounds})
        return sorted(detections, key=lambda item: -item['score'])


def annotate(frame, detections):
    image = frame.copy()
    for item in detections:
        x1, y1, x2, y2 = item['box']
        color = COLORS[item['class']]
        cv2.rectangle(image, (x1, y1), (x2, y2), color, 2)
        text = f"{NAMES[item['class']]} {item['score']:.2f}"
        (w, h), base = cv2.getTextSize(text, cv2.FONT_HERSHEY_SIMPLEX, .45, 1)
        y = max(h + 6, y1)
        x = max(0, min(x1, frame.shape[1] - w - 6))
        cv2.rectangle(image, (x, y-h-5), (x+w+5, y+base), color, -1)
        cv2.putText(image, text, (x+2, y-2), cv2.FONT_HERSHEY_SIMPLEX, .45, (16, 24, 24), 1, cv2.LINE_AA)
    return image
