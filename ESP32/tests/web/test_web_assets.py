#!/usr/bin/env python3
"""SUARA Embedded Web UI Verification Suite.

Checks:
1. All required web assets & generated header exist.
2. Zero external CDN/http(s) script/style/font dependencies.
3. Strict metrological honesty guardrails (no Class 1 Certified claim, required warnings & 10 evidence states).
4. Mandatory landing-page DOM ordering above the fold & balanced HTML / unique IDs.
5. Valid JavaScript syntax for all raw and packed-gzipped JS files via `node --check`.
6. Embedded header size budget (< 100 KiB gzip) and C/C++ compile + asset lookup test.
"""

from __future__ import annotations

import gzip
import re
import shutil
import subprocess
import sys
import tempfile
from html.parser import HTMLParser
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WEB_DIR = ROOT / "web"
GEN_HEADER = WEB_DIR / "generated" / "web_assets_embed.h"

REQUIRED_FILES = [
    "index.html",
    "styles.css",
    "app.js",
    "analyzer.js",
    "octave.js",
    "fft.js",
    "waveform.js",
    "calibration.js",
    "recording.js",
    "acoustics.js",
    "intelligence.js",
    "vision.js",
    "standards.js",
    "resources.js",
    "settings.js",
    "terminal.js",
    "report.js",
    "pack_assets.py",
]

VOID_TAGS = {
    "area", "base", "br", "col", "embed", "hr", "img", "input",
    "link", "meta", "param", "source", "track", "wbr",
}


class HtmlAuditParser(HTMLParser):
    def __init__(self) -> None:
        super().__init__()
        self.stack: list[str] = []
        self.errors: list[str] = []
        self.ids: list[str] = []
        self.links: list[str] = []
        self.scripts: list[str] = []

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        attr_map = dict(attrs)
        if "id" in attr_map and attr_map["id"]:
            self.ids.append(attr_map["id"])
        if tag == "link" and attr_map.get("href"):
            self.links.append(attr_map["href"] or "")
        if tag == "script" and attr_map.get("src"):
            self.scripts.append(attr_map["src"] or "")
        if tag not in VOID_TAGS:
            self.stack.append(tag)

    def handle_endtag(self, tag: str) -> None:
        if tag in VOID_TAGS:
            return
        if not self.stack or self.stack[-1] != tag:
            self.errors.append(f"Mismatched closing tag </{tag}> (stack={self.stack[-3:]})")
            return
        self.stack.pop()


def test_required_files_exist() -> None:
    for fname in REQUIRED_FILES:
        p = WEB_DIR / fname
        assert p.is_file(), f"Missing required web file: {p}"
    assert GEN_HEADER.is_file(), f"Missing generated header: {GEN_HEADER}"


def test_zero_external_cdn_or_frameworks() -> None:
    url_re = re.compile(r"https?://|//cdn\.|googleapis|jsdelivr|unpkg|cdnjs|cloudflare", re.I)
    for fname in REQUIRED_FILES:
        if fname.endswith(".py"):
            continue
        text = (WEB_DIR / fname).read_text(encoding="utf-8")
        matches = url_re.findall(text)
        assert not matches, f"External URL/CDN reference found in {fname}: {matches}"


def test_html_structure_and_mandatory_landing_order() -> None:
    html = (WEB_DIR / "index.html").read_text(encoding="utf-8")
    parser = HtmlAuditParser()
    parser.feed(html)
    assert not parser.errors, f"HTML errors: {parser.errors}"
    assert not parser.stack, f"Unclosed HTML tags: {parser.stack}"

    seen = set()
    dups = [i for i in parser.ids if i in seen or seen.add(i)]
    assert not dups, f"Duplicate HTML IDs: {dups}"

    # Verify all linked CSS and JS exist locally
    for ref in parser.links + parser.scripts:
        assert ref.startswith("/"), f"Expected root-relative embedded asset path, got {ref}"
        assert (WEB_DIR / ref.lstrip("/")).is_file(), f"Referenced asset missing: {ref}"

    # Verify mandatory clean above-the-fold DOM ordering on Live Analyzer
    ordered_ids = [
        "app-nav",
        "app-header",
        "primary-strip",
        "val-laeq",
        "val-lzeq",
        "val-lceq",
        "secondary-strip",
        "live-rec-bar",
        "primary-analyzer-grid",
        "panel-waveform",
        "panel-octave",
        "panel-fft",
        "analyzer-lower",
    ]
    positions = []
    for eid in ordered_ids:
        idx = html.find(f'id="{eid}"')
        assert idx != -1, f"Mandatory DOM element missing: #{eid}"
        positions.append((eid, idx))
    for i in range(len(positions) - 1):
        a_id, a_pos = positions[i]
        b_id, b_pos = positions[i + 1]
        assert a_pos < b_pos, f"Mandatory DOM order violated: #{a_id} ({a_pos}) must precede #{b_id} ({b_pos})"


def test_metrology_guardrails_and_honesty() -> None:
    all_text = "\n".join(
        (WEB_DIR / f).read_text(encoding="utf-8")
        for f in REQUIRED_FILES
        if not f.endswith(".py")
    )
    assert "Class 1 Certified" not in all_text or "NOT Class 1 Certified" in all_text
    assert "IEC 61672 Class 1 Design Target" in all_text
    assert "FACTORY ESTIMATE — NOT INDIVIDUALLY CALIBRATED" in all_text
    assert "Digital playback amplitude does not establish a known physical SPL." in all_text
    assert "NOT AN ACCREDITED CALIBRATION CERTIFICATE" in all_text
    assert "TEMPORAL_CORRELATION_ONLY" in all_text
    assert "UNRESOLVED_OVERLAPPING_SOURCES" in all_text
    assert "MODEL_NOT_INSTALLED" in all_text
    assert "CAMERA_UNAVAILABLE" in all_text

    # All 10 explicit evidence states must be present
    for st in [
        "NOT_IMPLEMENTED",
        "IMPLEMENTED_UNVERIFIED",
        "UNIT_TESTED",
        "NUMERICALLY_VERIFIED",
        "HARDWARE_BENCH_TESTED",
        "FIELD_EVALUATED",
        "CALIBRATED_REFERENCE",
        "EXTERNAL_LAB_VERIFIED",
        "NON_COMPLIANT_GAP",
        "NOT_APPLICABLE",
    ]:
        assert st in all_text, f"Missing explicit evidence state: {st}"


def test_js_syntax_raw_and_gzipped() -> None:
    node = shutil.which("node")
    assert node is not None, "node is required to validate JS syntax"

    for fname in REQUIRED_FILES:
        if not fname.endswith(".js"):
            continue
        res = subprocess.run([node, "--check", str(WEB_DIR / fname)], capture_output=True, text=True)
        assert res.returncode == 0, f"JS syntax error in {fname}:\n{res.stderr}"

    # Verify gzipped single-bundle payloads embedded in header parse cleanly (2 HTTP requests total!)
    hdr = GEN_HEADER.read_text(encoding="utf-8")
    arr_re = re.compile(r"static const uint8_t (suara_asset_[a-zA-Z0-9_]+_gz)\[(\d+)\] = \{([^}]+)\};", re.S)
    matches = arr_re.findall(hdr)
    assert len(matches) == 2, f"Expected 2 embedded gzip arrays (index.html+inline CSS & bundle.js), found {len(matches)}"

    total_gz = 0
    with tempfile.TemporaryDirectory() as tmp:
        for ident, length_str, body in matches:
            raw_bytes = bytes(int(tok.strip(), 16) for tok in body.split(",") if tok.strip())
            assert len(raw_bytes) == int(length_str), f"Length mismatch for {ident}"
            total_gz += len(raw_bytes)
            decompressed = gzip.decompress(raw_bytes).decode("utf-8")
            if ident == "suara_asset_index_html_gz":
                assert "<style>" in decompressed and "</style>" in decompressed
                assert '<script src="/bundle.js"></script>' in decompressed
                assert '<link rel="stylesheet"' not in decompressed
            if ident.endswith("_js_gz"):
                tmp_js = Path(tmp) / f"{ident}.js"
                tmp_js.write_text(decompressed, encoding="utf-8")
                res = subprocess.run([node, "--check", str(tmp_js)], capture_output=True, text=True)
                assert res.returncode == 0, f"Minified/gzipped JS syntax error in {ident}:\n{res.stderr}"

    assert total_gz < 100 * 1024, f"Gzip asset budget exceeded: {total_gz} B >= 102400 B"


def test_generated_header_compiles_cpp() -> None:
    gxx = shutil.which("g++")
    if gxx is None:
        return
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / "check_assets.cpp"
        exe = Path(tmp) / "check_assets.exe"
        src.write_text(
            f'#include "{GEN_HEADER.as_posix()}"\n'
            '#include <cassert>\n'
            '#include <cstdio>\n'
            'int main() {\n'
            '  const auto* idx = suara_web_find_asset("/");\n'
            '  assert(idx != nullptr && idx->is_gzip == 1 && idx->length > 0);\n'
            '  const auto* bundle = suara_web_find_asset("/bundle.js");\n'
            '  assert(bundle != nullptr && bundle->is_gzip == 1 && bundle->length > 0);\n'
            '  assert(suara_web_find_asset("/does-not-exist") == nullptr);\n'
            '  assert(SUARA_WEB_ASSETS_TOTAL_GZIP_BYTES < 100u * 1024u);\n'
            '  std::printf("C++ embed check PASS: %zu assets, %zu gzip bytes\\n",\n'
            '              SUARA_WEB_ASSETS_COUNT, SUARA_WEB_ASSETS_TOTAL_GZIP_BYTES);\n'
            '  return 0;\n'
            '}\n',
            encoding="utf-8",
        )
        c_res = subprocess.run([gxx, "-std=c++17", "-Wall", "-Wextra", "-Werror", str(src), "-o", str(exe)], capture_output=True, text=True)
        assert c_res.returncode == 0, f"C++ compile failed for web_assets_embed.h:\n{c_res.stderr}"
        r_res = subprocess.run([str(exe)], capture_output=True, text=True)
        assert r_res.returncode == 0, f"C++ asset runtime test failed:\n{r_res.stderr}"


def main() -> int:
    tests = [
        test_required_files_exist,
        test_zero_external_cdn_or_frameworks,
        test_html_structure_and_mandatory_landing_order,
        test_metrology_guardrails_and_honesty,
        test_js_syntax_raw_and_gzipped,
        test_generated_header_compiles_cpp,
    ]
    for fn in tests:
        fn()
        print(f"[PASS] {fn.__name__}")
    print(f"All {len(tests)} Python web verification checks passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
