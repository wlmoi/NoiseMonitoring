"""Build an offline interactive acoustic map from coarse local JSONL records."""

import argparse
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from services.soundscape import SoundscapeError, read_records  # noqa: E402


def build_map(source, destination):
    records, rejected = read_records(source)
    document = (ROOT / "ui/soundscape.html").read_text(encoding="utf-8")
    # Bundle local assets so exported surveys open offline as one portable file.
    document = document.replace(
        '<link rel="stylesheet" href="soundscape.css">',
        "<style>" + (ROOT / "ui/soundscape.css").read_text(encoding="utf-8") + "</style>",
    )
    script = (ROOT / "ui/soundscape.js").read_text(encoding="utf-8")
    document, count = re.subn(
        r'<script src="soundscape.js">\s*</script>',
        lambda _: "<script>" + script + "</script>",
        document,
    )
    if count != 1:
        raise SoundscapeError("Viewer template is missing its local script")
    # Escape script termination even though the whitelist rejects arbitrary labels.
    data = json.dumps(records, allow_nan=False, separators=(",", ":")).replace("<", "\\u003c")
    document = document.replace(
        '<script type="application/json" id="initial-records">[]</script>',
        '<script type="application/json" id="initial-records">' + data + "</script>",
    )
    target = Path(destination)
    target.parent.mkdir(parents=True, exist_ok=True)
    with target.open("x", encoding="utf-8") as stream:
        stream.write(document)
    return len(records), rejected


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, help="Coarse JSONL recording")
    parser.add_argument("--output", required=True, help="New offline HTML map")
    args = parser.parse_args(argv)
    try:
        count, rejected = build_map(args.input, args.output)
        print(f"Offline map created: {count} intervals; {rejected} invalid records excluded.")
        return 0
    except (SoundscapeError, OSError) as error:
        print(
            str(error)
            if isinstance(error, SoundscapeError)
            else "Survey input/output could not be accessed.",
            file=sys.stderr,
        )
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
