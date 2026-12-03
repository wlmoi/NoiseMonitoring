"""Compare two exported Flash RFs on the same annotated UVH-26 boxes."""

import argparse
from pathlib import Path
import re
import sys

import numpy as np


def read_export(path):
    code = path.read_text(encoding="utf-8")

    def section(name):
        return code.split(name + "[", 1)[1].split("{", 1)[1].split("};", 1)[0]

    trees = [int(offset) for offset in re.findall(r"\{(\d+)u,", section("kTreeSlices"))]
    nodes = [
        (int(f), int(left), int(right), int(leaf), np.float32(threshold))
        for f, left, right, leaf, threshold in re.findall(
            r"\{(-?\d+), (-?\d+), (-?\d+), (-?\d+), (-?\d+\.\d+)f\}",
            section("kNodes"),
        )
    ]
    leaves = np.array([int(q) for q in re.findall(r"\d+", section("kLeafProbsQ8"))]).reshape(-1, 4)
    return trees, nodes, leaves


def predict(features, model):
    trees, nodes, leaves = model
    scores = np.zeros((len(features), 4), dtype=int)
    for values, score in zip(features, scores):
        for offset in trees:
            node = 0
            while True:
                feature, left, right, leaf, threshold = nodes[offset + node]
                if leaf >= 0:
                    score += leaves[leaf]
                    break
                node = left if values[feature] <= threshold else right
    return scores


if __name__ == "__main__":
    import json

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("repo", type=Path)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("candidate", type=Path)
    args = parser.parse_args()
    sys.path.insert(0, str(args.repo / "ESP32/tools/training"))
    from train_vision_classifier import eval_4class, load_yolo_dataset

    X, y, split = load_yolo_dataset(args.dataset)
    test = split == 10
    baseline = args.repo / "ESP32/models/vision/suara_vision_rf_model.h"
    result = {
        name: eval_4class(y[test], predict(X[test], read_export(header)))
        for name, header in (("current_synthetic_model", baseline), ("candidate_uvh26_model", args.candidate))
    }
    print(json.dumps(result, indent=2))
