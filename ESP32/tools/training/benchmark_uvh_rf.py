"""Benchmark firmware-compatible Q8 Random Forests with validation-only selection."""

import argparse
import json
from pathlib import Path
import sys

import numpy as np

from compare_uvh_models import predict, read_export


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trainer_dir", type=Path)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    sys.path.insert(0, str(args.trainer_dir))
    from train_vision_classifier import (
        VisionRandomForest, eval_4class, export_vision_rf_header, load_yolo_dataset,
    )

    X, y, groups = load_yolo_dataset(args.dataset)
    train = np.flatnonzero(groups == 0)
    val, test = groups == 8, groups == 10
    class_count = np.bincount(y[train], minlength=4)
    if np.any(class_count == 0):
        raise ValueError("All four classes must be present in training data")
    args.output.mkdir(parents=True, exist_ok=True)
    candidates = {}
    for smoothing in (0.0, 0.5, 1.0):
        if smoothing == 0:
            rows = train
        else:
            probability = class_count[y[train]].astype(float) ** -smoothing
            rows = np.random.default_rng(42).choice(
                train, size=len(train), replace=True, p=probability / probability.sum()
            )
        model = VisionRandomForest().fit(X[rows], y[rows])
        header = args.output / f"rf-{smoothing}.h"
        flash = export_vision_rf_header(model, header, "UVH26_EXPERIMENT_BOX_CLASSIFICATION")
        validation = eval_4class(y[val], predict(X[val], read_export(header)))
        candidates[smoothing] = {"flash_bytes": flash, "validation": validation}
        print(smoothing, "val", validation["macro_f1"], "Flash", flash, flush=True)
    selected = max(candidates, key=lambda power: candidates[power]["validation"]["macro_f1"])
    report = {
        "train_support": class_count.tolist(),
        "selected_sampling_exponent": selected,
        "variants": candidates,
        "test": eval_4class(y[test], predict(X[test], read_export(args.output / f"rf-{selected}.h"))),
    }
    (args.output / "rf_benchmark.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report["test"]), flush=True)


if __name__ == "__main__":
    main()
