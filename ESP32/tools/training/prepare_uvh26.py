"""Download a reproducible UVH-26 ST subset in the SUARA trainer's YOLO layout."""

import argparse
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import random
import re
import shutil
import time
from urllib.error import URLError
from urllib.parse import quote
from urllib.request import urlopen


SOURCE = "https://huggingface.co/datasets/iisc-aim/UVH-26"
REVISION = "59f82c57821e8a54dc40bc1f42e83909dbad0b70"
CLASSES = ["motorcycle", "car", "van", "heavy_vehicle"]
CLASS_MAP = {
    "Two-wheeler": 0,
    "Hatchback": 1,
    "Sedan": 1,
    "SUV": 1,
    "MUV": 1,
    "Van": 2,
    "Bus": 3,
    "Truck": 3,
}


def download(url, path):
    if path.is_file() and path.stat().st_size:
        return
    temp = path.with_suffix(path.suffix + ".part")
    for attempt in range(3):
        try:
            with urlopen(url, timeout=45) as response, temp.open("wb") as out:
                shutil.copyfileobj(response, out)
                if not out.tell():
                    raise OSError("Empty download")
            temp.replace(path)
            return
        except (URLError, OSError):
            if attempt == 2:
                raise
            time.sleep(2 ** attempt)


def read_candidates(path):
    data = json.loads(path.read_bytes())
    categories = {row["id"]: row["name"] for row in data["categories"]}
    if not CLASS_MAP.keys() <= set(categories.values()):
        raise ValueError(f"Unexpected UVH-26 class names in {path}")
    images = {row["id"]: row for row in data["images"]}
    boxes = defaultdict(list)
    for row in data["annotations"]:
        name = categories[row["category_id"]]
        if name not in CLASS_MAP or row.get("iscrowd"):
            continue
        image = images[row["image_id"]]
        width, height = image["width"], image["height"]
        x, y, w, h = row["bbox"]
        left, top = max(0, x), max(0, y)
        right, bottom = min(width, x + w), min(height, y + h)
        if left >= right or top >= bottom:
            continue
        boxes[image["id"]].append((
            CLASS_MAP[name], (left + right) / (2 * width),
            (top + bottom) / (2 * height), (right - left) / width,
            (bottom - top) / height,
        ))
    return {images[key]["file_name"]: labels for key, labels in boxes.items()}


def select_frames(candidates, count, rng, excluded=()):
    """Allocate one quarter to each class, starting with scarce van scenes."""
    names = sorted(set(candidates).difference(excluded))
    rng.shuffle(names)
    selected = {}
    for offset, class_id in enumerate((2, 3, 1, 0)):
        quota = count // 4 + int(offset < count % 4)
        matches = [
            name for name in names if name not in selected
            and any(box[0] == class_id and box[3] * 160 >= 4 and box[4] * 120 >= 4
                    for box in candidates[name])
        ]
        if len(matches) < quota:
            raise ValueError(f"Only {len(matches)} eligible frames for {CLASSES[class_id]}")
        selected.update((name, candidates[name]) for name in matches[:quota])
    return selected


def resolve_paths(folder, names):
    # The annotation has basenames only. The Hub tree adds the actual shard path.
    url = f"https://huggingface.co/api/datasets/iisc-aim/UVH-26/tree/{REVISION}/{folder}/data?recursive=true"
    found = {}
    while url and len(found) < len(names):
        with urlopen(url, timeout=45) as response:
            for entry in json.load(response):
                path = entry["path"]
                name = path.rsplit("/", 1)[-1]
                if entry["type"] == "file" and name in names:
                    found[name] = path
            next_page = re.search(r'<([^>]+)>;\s*rel="next"', response.headers.get("Link", ""))
            url = next_page[1] if next_page else ""
    if set(found) != set(names):
        raise ValueError(f"Missing image paths in {folder}: {sorted(set(names) - set(found))[:5]}")
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--cache", required=True, type=Path)
    parser.add_argument("--train", type=int, default=72)
    parser.add_argument("--val", type=int, default=24)
    parser.add_argument("--test", type=int, default=32)
    parser.add_argument("--seed", type=int, default=42)
    args = parser.parse_args()
    if min(args.train, args.val, args.test) < len(CLASSES):
        parser.error("Each split must contain at least four frames")
    if args.output.exists() and any(args.output.iterdir()):
        parser.error("Output directory must be empty. The cache can be reused.")
    args.cache.mkdir(parents=True, exist_ok=True)
    upstream = {}
    for name in ("Train", "Val"):
        folder = f"UVH-26-{name}"
        annotation = f"UVH-26-ST-{name}.json"
        local = args.cache / annotation
        download(f"{SOURCE}/resolve/{REVISION}/{folder}/{annotation}", local)
        upstream[name] = read_candidates(local)
    rng = random.Random(args.seed)
    train = select_frames(upstream["Train"], args.train, rng)
    val = select_frames(upstream["Train"], args.val, rng, excluded=train)
    test = select_frames(upstream["Val"], args.test, rng, excluded=set(train) | set(val))
    paths = resolve_paths("UVH-26-Train", set(train) | set(val))
    paths.update(resolve_paths("UVH-26-Val", set(test)))
    manifest = {
        "source": SOURCE, "revision": REVISION, "annotations": "UVH-26-ST files",
        "license": "https://creativecommons.org/licenses/by/4.0/",
        "attribution": "UVH-26, Sharma et al., AIM @ IISc (2025), https://arxiv.org/abs/2511.02563",
        "changes": "Selected frames, clipped boxes, remapped classes and converted COCO to YOLO.",
        "seed": args.seed, "classes": CLASSES, "class_map": CLASS_MAP, "splits": {},
    }
    with ThreadPoolExecutor(max_workers=8) as pool:
        for split, frames in (("train", train), ("val", val), ("test", test)):
            image_dir = args.output / "images" / split
            label_dir = args.output / "labels" / split
            image_dir.mkdir(parents=True)
            label_dir.mkdir(parents=True)
            counts = Counter()
            jobs = []
            for name, labels in frames.items():
                jobs.append(pool.submit(download, f"{SOURCE}/resolve/{REVISION}/{quote(paths[name])}", image_dir / name))
                lines = []
                for class_id, *coords in labels:
                    lines.append(f"{class_id} " + " ".join(f"{value:.8f}" for value in coords))
                    counts[CLASSES[class_id]] += 1
                (label_dir / Path(name).with_suffix(".txt")).write_text("\n".join(lines) + "\n", encoding="utf-8")
            for job in jobs:
                job.result()
            manifest["splits"][split] = {"images": sorted(paths[name] for name in frames), "boxes": dict(counts)}
            print(f"{split}: {len(frames)} frames, {dict(counts)}", flush=True)
    (args.output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
