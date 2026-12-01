"""
B200-Traffic-CV — Live and Prerecorded Demonstration Interface

Runs the complete real-time computer vision subsystem:
Frame -> YOLO11s -> ByteTrack -> Counting -> Speed -> Aggregasi

Supports live camera, recorded MP4/AVI video files, and synthetic traffic generator.
Renders detection boxes, tracking IDs, trajectory trails, counting lines, speeds,
live metrics sidebar, and algorithm explanation panel.

Requirements: Section 10, Step 9.
"""
from __future__ import annotations

import argparse
import logging
import os
import sys
import time
from pathlib import Path

# Add project root to sys.path
PROJECT_ROOT = Path(__file__).resolve().parent.parent
if str(PROJECT_ROOT) not in sys.path:
    sys.path.insert(0, str(PROJECT_ROOT))

# Safe environment variables
os.environ.setdefault("YOLO_CONFIG_DIR", str(PROJECT_ROOT / ".ultralytics"))
os.environ.setdefault("MPLCONFIGDIR", str(PROJECT_ROOT / ".matplotlib"))

import cv2
import numpy as np

from src.capture.video_capture import FramePacket, VideoCapture
from src.pipeline import TrafficPipeline

logging.basicConfig(level=logging.INFO, format="%(asctime)s [%(levelname)s] %(message)s")
logger = logging.getLogger(__name__)


def create_synthetic_stream(num_frames: int = 300):
    """Generates synthetic 1280x720 RGB8 frames with moving vehicles for demo purposes."""
    for fid in range(num_frames):
        ts = time.time()
        # Create road background
        frame = np.full((720, 1280, 3), 35, dtype=np.uint8)
        # Asphalt road surface
        frame[150:720, 200:1080] = 60
        # Lane markings (dashed white center line)
        for ly in range(160, 720, 50):
            frame[ly:ly + 25, 638:642] = 220
        # Road shoulder yellow lines
        frame[150:720, 220:225] = [0, 200, 220]
        frame[150:720, 1055:1060] = [0, 200, 220]

        # Vehicle 1: Car moving downward (lane 1)
        y1 = int((fid * 7) % 650) + 100
        cv2.rectangle(frame, (400, y1), (490, y1 + 90), (0, 180, 0), -1)
        cv2.rectangle(frame, (415, y1 + 15), (475, y1 + 65), (50, 50, 50), -1)  # Windshield

        # Vehicle 2: Motorcycle moving downward (lane 2)
        if fid > 30:
            y2 = int(((fid - 30) * 11) % 650) + 100
            cv2.rectangle(frame, (750, y2), (775, y2 + 50), (220, 220, 0), -1)

        # Vehicle 3: Heavy Truck moving downward (lane 1)
        if fid > 100:
            y3 = int(((fid - 100) * 5) % 650) + 80
            cv2.rectangle(frame, (370, y3), (510, y3 + 160), (0, 0, 200), -1)

        yield FramePacket(frame_id=fid, capture_timestamp=ts, image=frame, source_id="synthetic_stream")
        time.sleep(0.01)  # Slight pacing


def main():
    parser = argparse.ArgumentParser(description="B200 Traffic CV Demonstration")
    parser.add_argument("--source", type=str, default="synth",
                        help="Video source: file path, camera index (0), or 'synth' for synthetic generator")
    parser.add_argument("--config-dir", type=str, default="configs", help="Configuration directory")
    parser.add_argument("--max-frames", type=int, default=300, help="Max frames to process in demo mode")
    parser.add_argument("--no-display", action="store_true", default=False, help="Headless mode (save to video)")
    parser.add_argument("--save-video", type=str, default="artifacts/demo_output.mp4", help="Path to save output video")
    parser.add_argument("--save-snapshot", type=str, default="artifacts/demo_screenshot.png", help="Path to save demo screenshot")
    args = parser.parse_args()

    artifacts_dir = PROJECT_ROOT / "artifacts"
    artifacts_dir.mkdir(parents=True, exist_ok=True)

    logger.info("Initializing B200 Traffic Monitoring Pipeline...")
    pipeline = TrafficPipeline(config_dir=PROJECT_ROOT / args.config_dir)
    if not pipeline.initialize():
        logger.error("Pipeline initialization failed. Exiting.")
        sys.exit(1)

    logger.info("Starting demo with source: %s", args.source)

    # Setup video writer if output is requested
    out_video = None
    save_path = PROJECT_ROOT / args.save_video
    fourcc = cv2.VideoWriter_fourcc(*"mp4v")

    snapshot_saved = False
    frame_count = 0

    try:
        if args.source.lower() == "synth":
            packet_generator = create_synthetic_stream(num_frames=args.max_frames)
        else:
            source_val = int(args.source) if args.source.isdigit() else args.source
            cap_reader = VideoCapture(source=source_val, width=1280, height=720, fps=30)
            cap_reader.start()

            def capture_gen():
                while cap_reader.is_alive():
                    pkt = cap_reader.read(timeout=1.0)
                    if pkt is None:
                        break
                    yield pkt
                cap_reader.stop()

            packet_generator = capture_gen()

        for packet in packet_generator:
            frame_count += 1
            if frame_count > args.max_frames:
                break

            result = pipeline.process_frame(
                packet,
                render_visualization=True,
                laeq_60s_dba=65.2,  # Example simulated acoustic level
            )

            disp_frame = result.processed_image

            if disp_frame is not None:
                # Save demo video frame
                if out_video is None and args.save_video:
                    h, w = disp_frame.shape[:2]
                    out_video = cv2.VideoWriter(str(save_path), fourcc, 25.0, (w, h))

                if out_video is not None:
                    out_video.write(disp_frame)

                # Save snapshot at frame 50 or 100 for verification artifacts
                if (frame_count == 40 or frame_count == 100) and not snapshot_saved:
                    shot_path = PROJECT_ROOT / args.save_snapshot
                    cv2.imwrite(str(shot_path), disp_frame)
                    logger.info("Saved demonstration screenshot -> %s", shot_path)
                    snapshot_saved = True

                # Interactive display window (if not headless)
                if not args.no_display:
                    try:
                        cv2.imshow("B200 Traffic Monitor - YOLO11 Demo", disp_frame)
                        key = cv2.waitKey(1) & 0xFF
                        if key == ord("q"):
                            logger.info("Quit requested by user.")
                            break
                        elif key == ord("s"):
                            snap_p = artifacts_dir / f"manual_snapshot_{frame_count}.png"
                            cv2.imwrite(str(snap_p), disp_frame)
                            logger.info("Saved snapshot -> %s", snap_p)
                        elif key == ord("r"):
                            pipeline.counter.reset()
                            logger.info("Counters reset.")
                    except Exception:
                        pass  # Headless environment fallback

            if frame_count % 30 == 0:
                summary = pipeline.benchmark.get_summary()
                counts = pipeline.counter.get_cumulative_counts()
                logger.info(
                    "Frame %d | FPS: %.1f | Counts: Motor=%d Car=%d Van=%d Heavy=%d (Total=%d)",
                    frame_count, summary.avg_fps,
                    counts.get("motorcycle", 0), counts.get("car", 0),
                    counts.get("van", 0), counts.get("heavy_vehicle", 0),
                    sum(counts.values()),
                )

    except KeyboardInterrupt:
        logger.info("Interrupted by user.")
    finally:
        if out_video is not None:
            out_video.release()
            logger.info("Saved demo video artifact -> %s", save_path)
        try:
            cv2.destroyAllWindows()
        except Exception:
            pass
        pipeline.shutdown()

    # Final summary report
    bench_summary = pipeline.benchmark.get_summary()
    counts = pipeline.counter.get_cumulative_counts()
    print("\n" + "=" * 50)
    print("DEMONSTRATION RUN SUMMARY")
    print("=" * 50)
    print(f"Total Frames Processed : {frame_count}")
    print(f"Average Pipeline FPS   : {bench_summary.avg_fps:.1f}")
    print(f"Median Frame Latency   : {bench_summary.median_latency_ms:.1f} ms")
    print(f"Total Vehicles Counted : {sum(counts.values())}")
    for cls_name, cnt in counts.items():
        print(f"  - {cls_name:14s}: {cnt}")
    print("=" * 50 + "\n")


if __name__ == "__main__":
    main()
