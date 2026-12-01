"""
Training and Fine-Tuning Script for B200 Four-Class Vehicle Detector.

Usage:
    python scripts/train.py --config configs/model.yaml
    python scripts/train.py --model models/yolo11n.pt --config configs/model.yaml
    python scripts/train.py --resume artifacts/training/yolo11s_b200/weights/last.pt
"""
from __future__ import annotations

import argparse
import logging
import os
import sys
from pathlib import Path

# Add project root to sys.path
PROJECT_ROOT = Path(__file__).resolve().parent.parent
if str(PROJECT_ROOT) not in sys.path:
    sys.path.insert(0, str(PROJECT_ROOT))

# Safe environment variables for ultralytics and matplotlib
os.environ.setdefault("YOLO_CONFIG_DIR", str(PROJECT_ROOT / ".ultralytics"))
os.environ.setdefault("MPLCONFIGDIR", str(PROJECT_ROOT / ".matplotlib"))

import yaml

logging.basicConfig(level=logging.INFO, format="%(asctime)s [%(levelname)s] %(message)s")
logger = logging.getLogger(__name__)


def parse_args():
    parser = argparse.ArgumentParser(description="Train YOLO11 for B200 4-Class Vehicle Detection")
    parser.add_argument("--config", type=str, default="configs/model.yaml", help="Path to model config")
    parser.add_argument("--data", type=str, default="dataset/data.yaml", help="Path to dataset descriptor")
    parser.add_argument("--model", type=str, default="models/yolo11s.pt", help="Base model weights")
    parser.add_argument("--epochs", type=int, default=None, help="Override epoch count")
    parser.add_argument("--batch", type=int, default=None, help="Override batch size")
    parser.add_argument("--imgsz", type=int, default=640, help="Input image size")
    parser.add_argument("--device", type=str, default=None, help="Device (cpu, 0, cuda:0)")
    parser.add_argument("--resume", type=str, default=None, help="Resume training from checkpoint")
    return parser.parse_args()


def main():
    args = parse_args()
    config_path = PROJECT_ROOT / args.config
    data_path = PROJECT_ROOT / args.data

    if not config_path.exists():
        logger.error("Configuration file not found at %s", config_path)
        sys.exit(1)

    with open(config_path, "r", encoding="utf-8") as f:
        cfg = yaml.safe_load(f)

    train_cfg = cfg.get("training", {})
    model_cfg = cfg.get("model", {})

    # Check dataset existence
    if not data_path.exists():
        logger.error(
            "Dataset descriptor not found at %s.\n"
            "To train a custom 4-class B200 detector, you must supply labeled data in:\n"
            "  dataset/images/train/ and dataset/labels/train/\n"
            "  dataset/images/val/ and dataset/labels/val/\n"
            "Refer to docs/DATASET_PROVENANCE.md for the annotation guideline.",
            data_path,
        )
        sys.exit(1)

    with open(data_path, "r", encoding="utf-8") as f:
        data_dict = yaml.safe_load(f)

    # Validate classes
    nc = data_dict.get("nc", 0)
    if nc != 4:
        logger.error("B200 requires exactly 4 classes (motorcycle, car, van, heavy_vehicle). Found nc=%d", nc)
        sys.exit(1)

    from ultralytics import YOLO

    model_target = args.resume if args.resume else args.model
    logger.info("Initializing YOLO model: %s", model_target)
    model = YOLO(model_target)

    epochs = args.epochs or train_cfg.get("epochs", 100)
    batch = args.batch or train_cfg.get("batch", 16)
    device = args.device or model_cfg.get("device", "cpu")
    project = str(PROJECT_ROOT / train_cfg.get("project", "artifacts/training"))
    name = train_cfg.get("name", "yolo11s_b200")

    logger.info(
        "Starting fine-tuning: epochs=%d, batch=%d, imgsz=%d, device=%s, project=%s",
        epochs, batch, args.imgsz, device, project,
    )

    try:
        results = model.train(
            data=str(data_path),
            epochs=epochs,
            batch=batch,
            imgsz=args.imgsz,
            device=device,
            patience=train_cfg.get("patience", 20),
            optimizer=train_cfg.get("optimizer", "SGD"),
            lr0=train_cfg.get("lr0", 0.01),
            lrf=train_cfg.get("lrf", 0.01),
            weight_decay=train_cfg.get("weight_decay", 0.0005),
            warmup_epochs=train_cfg.get("warmup_epochs", 3),
            seed=train_cfg.get("seed", 42),
            workers=train_cfg.get("workers", 4),
            project=project,
            name=name,
            resume=bool(args.resume),
            verbose=True,
        )
        logger.info("Training complete. Results saved in %s/%s", project, name)
    except Exception as exc:
        logger.error("Training halted with error: %s", exc, exc_info=True)
        sys.exit(1)


if __name__ == "__main__":
    main()
