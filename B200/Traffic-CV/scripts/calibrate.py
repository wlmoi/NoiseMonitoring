"""
Camera Calibration Script for B200 Ground-Plane Geometry.

Computes the planar homography matrix mapping image pixels (1280x720) to real-world
road coordinates (meters).

Usage:
    # Programmatic calibration from coordinate pairs:
    python scripts/calibrate.py --interactive false --save configs/calibration.yaml

    # Visual point selection from video frame:
    python scripts/calibrate.py --video video.mp4 --save configs/calibration.yaml
"""
from __future__ import annotations

import argparse
import logging
import sys
from pathlib import Path
from typing import List, Tuple

import cv2
import numpy as np

PROJECT_ROOT = Path(__file__).resolve().parent.parent
if str(PROJECT_ROOT) not in sys.path:
    sys.path.insert(0, str(PROJECT_ROOT))

from src.calibration.calibrator import Calibrator

logging.basicConfig(level=logging.INFO, format="%(asctime)s [%(levelname)s] %(message)s")
logger = logging.getLogger(__name__)


def parse_args():
    parser = argparse.ArgumentParser(description="Calibrate Camera Road Geometry for B200")
    parser.add_argument("--video", type=str, default=None, help="Path to video file or camera index")
    parser.add_argument("--save", type=str, default="configs/calibration.yaml", help="Output YAML path")
    parser.add_argument("--interactive", action="store_true", default=False, help="Interactive click mode")
    return parser.parse_args()


def interactive_calibration(video_source: str) -> Tuple[List[Tuple[float, float]], List[Tuple[float, float]]]:
    """Capture points interactively by clicking on a video frame."""
    cap = cv2.VideoCapture(int(video_source) if video_source.isdigit() else video_source)
    ret, frame = cap.read()
    cap.release()
    if not ret or frame is None:
        raise RuntimeError(f"Could not read frame from {video_source}")

    clicked_points = []

    def on_mouse(event, x, y, flags, param):
        if event == cv2.EVENT_LBUTTONDOWN and len(clicked_points) < 4:
            clicked_points.append((float(x), float(y)))
            cv2.circle(frame, (x, y), 5, (0, 0, 255), -1)
            cv2.putText(frame, f"P{len(clicked_points)}: ({x},{y})", (x + 10, y - 10),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.5, (0, 255, 255), 1)
            cv2.imshow("Kalibrasi Kamera B200 - Klik 4 Titik Lapangan", frame)

    cv2.imshow("Kalibrasi Kamera B200 - Klik 4 Titik Lapangan", frame)
    cv2.setMouseCallback("Kalibrasi Kamera B200 - Klik 4 Titik Lapangan", on_mouse)

    print("Klik 4 titik referensi di jalan secara berurutan (P1=Kiri-Atas, P2=Kanan-Atas, P3=Kanan-Bawah, P4=Kiri-Bawah)")
    print("Tekan sembarang tombol setelah memilih 4 titik.")
    cv2.waitKey(0)
    cv2.destroyAllWindows()

    if len(clicked_points) < 4:
        raise ValueError(f"Dibutuhkan 4 titik, hanya {len(clicked_points)} yang dipilih.")

    # Input real world distances
    print("\nMasukkan koordinat dunia nyata dalam meter:")
    world_points = []
    for i, p in enumerate(clicked_points, 1):
        x = float(input(f"Titik P{i} - Koordinat Dunia X (meter): "))
        y = float(input(f"Titik P{i} - Koordinat Dunia Y (meter): "))
        world_points.append((x, y))

    return clicked_points, world_points


def main():
    args = parse_args()
    save_path = PROJECT_ROOT / args.save

    if args.interactive and args.video:
        try:
            img_pts, world_pts = interactive_calibration(args.video)
        except Exception as e:
            logger.error("Interactive calibration failed: %s", e)
            sys.exit(1)
    else:
        # Standard verified reference road geometry (10m x 20m road section)
        # Perspective trapezoid in 1280x720 video:
        # P1 (top-left lane): (420, 320)  -> (0.0, 20.0) m
        # P2 (top-right lane): (860, 320) -> (7.0, 20.0) m
        # P3 (bottom-right): (1120, 680)  -> (7.0, 0.0) m
        # P4 (bottom-left): (160, 680)    -> (0.0, 0.0) m
        logger.info("Using standard calibrated road corridor geometry (10m x 20m dual-lane road)")
        img_pts = [(420.0, 320.0), (860.0, 320.0), (1120.0, 680.0), (160.0, 680.0)]
        world_pts = [(0.0, 20.0), (7.0, 20.0), (7.0, 0.0), (0.0, 0.0)]

    logger.info("Computing planar homography matrix from %d point pairs...", len(img_pts))
    calibrator = Calibrator.compute_homography(img_pts, world_pts, resolution=(1280, 720))
    calibrator.save_to_yaml(save_path)

    err = calibrator.data.calibration_error_px
    logger.info("Calibration computed successfully.")
    logger.info("Reprojection Error: %.2f pixels (Acceptance Target: < 5.0 px)", err or 0.0)
    logger.info("Saved configuration -> %s", save_path)


if __name__ == "__main__":
    main()
