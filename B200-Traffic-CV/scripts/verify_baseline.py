"""
Baseline verification script for B200-Traffic-CV.
Loads YOLO11s, runs inference on a synthetic 1280x720 image, and saves a JSON summary.
"""
import os
import sys
from pathlib import Path

# Set config dirs before importing ultralytics / matplotlib
PROJECT_ROOT = Path(__file__).resolve().parent.parent
os.environ.setdefault("YOLO_CONFIG_DIR", str(PROJECT_ROOT / ".ultralytics"))
os.environ.setdefault("MPLCONFIGDIR", str(PROJECT_ROOT / ".matplotlib"))

import json
import time
import numpy as np

ARTIFACTS_DIR = PROJECT_ROOT / "artifacts"
ARTIFACTS_DIR.mkdir(parents=True, exist_ok=True)

def main():
    import ultralytics
    print(f"ultralytics version : {ultralytics.__version__}")

    from ultralytics import YOLO

    model_path = PROJECT_ROOT / "models" / "yolo11s.pt"
    if not model_path.exists():
        model_path = PROJECT_ROOT / "yolo11s.pt"
    print(f"Loading {model_path} …")
    model = YOLO(str(model_path))

    # synthetic test image (black, 1280x720, uint8)
    img = np.zeros((720, 1280, 3), dtype=np.uint8)

    # warm-up run
    _ = model(img, verbose=False)

    # timed inference
    t0 = time.perf_counter()
    results = model(img, verbose=False)
    elapsed_ms = (time.perf_counter() - t0) * 1000

    result = results[0]
    num_detections = len(result.boxes) if result.boxes is not None else 0

    try:
        device_str = str(model.device)
    except Exception:
        device_str = "unknown"

    try:
        import io, contextlib
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            model.info(verbose=False)
        model_info_str = buf.getvalue().strip()
    except Exception as e:
        model_info_str = f"(could not retrieve: {e})"

    print(f"Device              : {device_str}")
    print(f"Inference time (ms) : {elapsed_ms:.1f}")
    print(f"Number of detections: {num_detections}")
    print(f"Model info          : {model_info_str}")

    summary = {
        "ultralytics_version": ultralytics.__version__,
        "model_weights": "yolo11s.pt",
        "device": device_str,
        "input_shape": [720, 1280, 3],
        "inference_time_ms": round(elapsed_ms, 2),
        "num_detections": num_detections,
        "model_info": model_info_str,
        "status": "PASS",
    }

    out_path = ARTIFACTS_DIR / "baseline_check.json"
    out_path.write_text(json.dumps(summary, indent=2))
    print(f"\nBaseline summary saved → {out_path}")
    print(json.dumps(summary, indent=2))

if __name__ == "__main__":
    main()
