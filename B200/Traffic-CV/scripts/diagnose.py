"""
Standalone B200-Traffic-CV diagnostic utility.

Usage:
    python scripts/diagnose.py
    python scripts/diagnose.py --model models/yolo11n.pt --webcam 0
"""
from __future__ import annotations

import argparse
import json
import os
import sys
from pathlib import Path

PROJECT_ROOT = Path(__file__).resolve().parent.parent
if str(PROJECT_ROOT) not in sys.path:
    sys.path.insert(0, str(PROJECT_ROOT))
os.environ.setdefault("YOLO_CONFIG_DIR", str(PROJECT_ROOT / ".ultralytics"))
os.environ.setdefault("MPLCONFIGDIR", str(PROJECT_ROOT / ".matplotlib"))


def status(name: str, result: str, detail: str) -> dict:
    print(f"[{result}] {name}: {detail}")
    return {"check": name, "status": result, "detail": detail}


def main() -> int:
    parser = argparse.ArgumentParser(description="Diagnose B200-Traffic-CV dependencies and inputs")
    parser.add_argument("--model", default="models/yolo11s.pt")
    parser.add_argument("--webcam", type=int, default=0)
    parser.add_argument("--json", action="store_true", help="Emit machine-readable JSON")
    args = parser.parse_args()

    results = []
    try:
        import cv2
        results.append(status("opencv", "PASS", cv2.__version__))
    except Exception as exc:
        results.append(status("opencv", "FAIL", str(exc)))

    try:
        import ultralytics
        version = ultralytics.__version__
        results.append(status(
            "ultralytics",
            "PASS" if version == "8.3.40" else "FAIL",
            f"installed={version}; expected=8.3.40",
        ))
    except Exception as exc:
        results.append(status("ultralytics", "FAIL", str(exc)))

    model_path = (PROJECT_ROOT / args.model).resolve()
    if not model_path.exists():
        results.append(status("model", "FAIL", f"missing: {model_path}"))
    else:
        try:
            from src.detection.detector import VehicleDetector
            detector = VehicleDetector(weights_path=model_path)
            detector.load()
            results.append(status(
                "model_schema",
                "PASS" if detector.model_status.startswith("verified") else "FAIL",
                f"{detector.model_schema}: {detector.model_warning or 'verified schema'}",
            ))
        except Exception as exc:
            results.append(status("model_schema", "FAIL", str(exc)))

    try:
        import cv2
        cap = cv2.VideoCapture(args.webcam)
        opened = cap.isOpened()
        cap.release()
        results.append(status(
            "webcam",
            "PASS" if opened else "NOT_TESTED",
            f"index {args.webcam} opened" if opened else f"index {args.webcam} unavailable in this environment",
        ))
    except Exception as exc:
        results.append(status("webcam", "NOT_TESTED", str(exc)))

    if args.json:
        print(json.dumps(results, indent=2))

    failed = any(item["status"] == "FAIL" for item in results)
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
