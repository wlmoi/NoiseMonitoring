"""Add training frames only, keeping the original UVH-26 validation and test sets."""

from concurrent.futures import ThreadPoolExecutor
import argparse
import json
from pathlib import Path
import random
import shutil
import re
from urllib.parse import quote
from urllib.request import urlopen
from urllib.error import URLError

from prepare_uvh26 import SOURCE, REVISION, read_candidates, download


def resolve_paths(names, cache):
    cache.mkdir(parents=True, exist_ok=True)
    url = f"https://huggingface.co/api/datasets/iisc-aim/UVH-26/tree/{REVISION}/UVH-26-Train/data?recursive=true"
    found = {}
    page = 0
    while url and len(found) < len(names):
        path = cache / f"{page:03}.json"
        if not path.exists():
            for attempt in range(5):
                try:
                    with urlopen(url, timeout=20) as response:
                        entries = json.load(response)
                        link = response.headers.get("Link", "")
                    path.write_text(json.dumps([entries, link]), encoding="utf-8")
                    break
                except (URLError, TimeoutError, OSError):
                    if attempt == 4:
                        raise
        entries, link = json.loads(path.read_text(encoding="utf-8"))
        for entry in entries:
            name = Path(entry["path"]).name
            if entry["type"] == "file" and name in names:
                found[name] = entry["path"]
        match = re.search(r'<([^>]+)>;\s*rel="next"', link)
        url = match[1] if match else ""
        page += 1
    if set(found) != set(names):
        raise ValueError(f"Could not locate {len(set(names) - set(found))} images")
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pilot", type=Path)
    parser.add_argument("annotations", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    pilot, annotations, output = args.pilot.resolve(), args.annotations, args.output.resolve()
    if output == pilot or output.is_relative_to(pilot):
        parser.error("Use an output directory outside the pilot")
    manifest = json.loads((pilot / "manifest.json").read_text(encoding="utf-8"))
    if manifest["revision"] != REVISION:
        parser.error("The pilot uses a different UVH-26 revision")
    reserved = {
        Path(path).name for section in manifest["splits"].values() for path in section["images"]
    }
    candidates = read_candidates(annotations)
    names = sorted(set(candidates) - reserved)
    random.Random(314).shuffle(names)
    selected = {}
    for class_id, quota in ((2, 192), (3, 96), (1, 48), (0, 48)):
        matches = [
            name for name in names if name not in selected
            and any(k == class_id and w * 320 >= 6 and h * 240 >= 6
                    for k, _, _, w, h in candidates[name])
        ]
        if len(matches) < quota:
            raise ValueError(f"Insufficient source frames for {class_id}: {len(matches)}")
        selected.update((name, candidates[name]) for name in matches[:quota])
    paths = resolve_paths(set(selected), annotations.parent / REVISION / "train-tree")
    for folder in ("images", "labels"):
        for split in ("train", "val", "test"):
            shutil.copytree(pilot / folder / split, output / folder / split, dirs_exist_ok=True)
    print(f"Preparing {len(paths)} additional training frames", flush=True)

    def save_frame(name):
        download(f"{SOURCE}/resolve/{REVISION}/{quote(paths[name])}", output / "images" / "train" / name)
        lines = [
            f"{class_id} " + " ".join(f"{value:.8f}" for value in coords)
            for class_id, *coords in selected[name]
        ]
        (output / "labels" / "train" / Path(name).with_suffix(".txt")).write_text(
            "\n".join(lines) + "\n", encoding="utf-8"
        )

    with ThreadPoolExecutor(max_workers=12) as pool:
        for i, _ in enumerate(pool.map(save_frame, selected), 1):
            if i % 48 == 0:
                print(f"{i}/{len(paths)} ready", flush=True)
    manifest["additional_training_images"] = sorted(paths.values())
    manifest["additional_training_selection"] = {
        "seed": 314, "quotas": {"van": 192, "heavy_vehicle": 96, "car": 48, "motorcycle": 48},
    }
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
