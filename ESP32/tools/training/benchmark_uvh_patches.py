"""Compare a small grayscale box classifier at two camera resolutions on locked splits."""

import argparse
import copy
import json
from pathlib import Path
import sys

import cv2
import numpy as np
import torch
from torch import nn
from torch.nn import functional as F


def load_patches(root):
    samples = {}
    cv2.setNumThreads(1)
    for split in ("train", "val", "test"):
        crops, classes = [], []
        for image_path in sorted((root / "images" / split).glob("*.png")):
            labels = root / "labels" / split / image_path.with_suffix(".txt").name
            source = cv2.imread(str(image_path), cv2.IMREAD_GRAYSCALE)
            if source is None:
                raise ValueError(f"Cannot decode {image_path}")
            frames = [cv2.resize(source, (w, h), interpolation=cv2.INTER_AREA)
                      for w, h in ((160, 120), (320, 240))]
            for line in labels.read_text(encoding="utf-8").splitlines():
                target, cx, cy, bw, bh = map(float, line.split())
                views = []
                for frame in frames:
                    h, w = frame.shape
                    x0 = max(0, int((cx - bw / 2) * w))
                    y0 = max(0, int((cy - bh / 2) * h))
                    x1 = min(w, max(x0 + 1, int(np.ceil((cx + bw / 2) * w))))
                    y1 = min(h, max(y0 + 1, int(np.ceil((cy + bh / 2) * h))))
                    roi = frame[y0:y1, x0:x1]
                    height, width = roi.shape
                    scale = 30 / max(height, width)
                    pw, ph = max(1, round(width * scale)), max(1, round(height * scale))
                    patch = cv2.resize(roi, (pw, ph), interpolation=cv2.INTER_LINEAR)
                    canvas = np.zeros((32, 32), dtype=np.uint8)
                    left, top = (32 - pw) // 2, (32 - ph) // 2
                    canvas[top:top + ph, left:left + pw] = patch
                    views.append(canvas)
                crops.append(views)
                classes.append(int(target))
        if set(classes) != {0, 1, 2, 3}:
            raise ValueError(f"Incomplete class support in {split}")
        samples[split] = (np.asarray(crops), np.asarray(classes, dtype=np.int64))
    return samples


def net():
    return nn.Sequential(
        nn.Conv2d(1, 12, 3, padding=1), nn.ReLU(), nn.MaxPool2d(2),
        nn.Conv2d(12, 20, 3, padding=1), nn.ReLU(), nn.MaxPool2d(2),
        nn.Conv2d(20, 32, 3, padding=1), nn.ReLU(), nn.MaxPool2d(2),
        nn.Flatten(), nn.Linear(32 * 4 * 4, 4),
    )


def train(train, val, eval_4class):
    torch.manual_seed(42)
    model = net()
    optimizer = torch.optim.AdamW(model.parameters(), lr=0.002)
    x, y = train
    val_x, val_y = val
    class_weight = torch.bincount(y).float().rsqrt()[y]
    rng = torch.Generator().manual_seed(42)
    best = None
    for epoch in range(1, 25):
        model.train()
        for batch in torch.multinomial(class_weight, len(y), replacement=True, generator=rng).split(96):
            patches = x[batch]
            flip = torch.rand((len(batch), 1, 1, 1), generator=rng) < 0.5
            patches = torch.where(flip, torch.flip(patches, [3]), patches)
            gain = 0.8 + torch.rand((len(batch), 1, 1, 1), generator=rng) * 0.4
            patches = (patches * gain).clamp(0, 1)
            loss = F.cross_entropy(model(patches), y[batch])
            optimizer.zero_grad(set_to_none=True)
            loss.backward()
            optimizer.step()
        model.eval()
        with torch.no_grad():
            metrics = eval_4class(val_y.numpy(), model(val_x).numpy())
        if best is None or metrics["macro_f1"] > best[0]["macro_f1"]:
            best = metrics, copy.deepcopy(model.state_dict()), epoch
    return best


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trainer_dir", type=Path)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    sys.path.insert(0, str(args.trainer_dir))
    from train_vision_classifier import eval_4class

    torch.set_num_threads(4)
    args.output.mkdir(parents=True, exist_ok=True)
    samples = load_patches(args.dataset)
    results = {}
    for index, resolution in enumerate(("160x120", "320x240")):
        data = {split: (torch.from_numpy(x[:, index, None]).float() / 255, torch.from_numpy(y))
                for split, (x, y) in samples.items()}
        val_metrics, weights, epoch = train(data["train"], data["val"], eval_4class)
        result = {"validation": val_metrics, "epoch": epoch}
        results[resolution] = result
        torch.save(weights, args.output / (resolution + ".pt"))
        print(resolution, "val", val_metrics["macro_f1"], "epoch", epoch, flush=True)
    selected = max(results, key=lambda key: results[key]["validation"]["macro_f1"])
    model = net()
    model.load_state_dict(torch.load(args.output / (selected + ".pt"), weights_only=True))
    model.eval()
    idx = ("160x120", "320x240").index(selected)
    test_x, test_y = samples["test"]
    with torch.no_grad():
        logits = model(torch.from_numpy(test_x[:, idx, None]).float() / 255).numpy()
    report = {
        "selected_by_validation": selected, "variants": results,
        "parameter_count": sum(p.numel() for p in model.parameters()),
        "test": eval_4class(test_y, logits),
    }
    (args.output / "patch_benchmark.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report["test"]), flush=True)


if __name__ == "__main__":
    main()
