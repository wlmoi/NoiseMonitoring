"""Compatibility checks captured before production refactoring."""

import ast
import hashlib
import inspect
import json
import os
from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
os.environ.setdefault("MPLCONFIGDIR", str(ROOT / ".cache/matplotlib"))
import main  # noqa: E402
import octave_filter  # noqa: E402
import penjumlahan_log  # noqa: E402

BASELINE = json.loads((ROOT / "tests/fixtures/compatibility_baseline.json").read_text())


class CompatibilityTests(unittest.TestCase):
    def test_frequency_metadata_matches_original_publisher(self):
        from config.telemetry import FREQUENCY_KEYS, NOMINAL_LABELS

        original = ast.parse((ROOT.parent / "Software/main.py").read_text(encoding="utf-8"))
        publisher = next(
            node
            for node in original.body
            if isinstance(node, ast.FunctionDef) and node.name == "publisher_process"
        )
        metadata = {
            node.targets[0].id: ast.literal_eval(node.value)
            for node in publisher.body
            if isinstance(node, ast.Assign)
            and isinstance(node.targets[0], ast.Name)
            and node.targets[0].id in {"nominal_labels", "freq_keys"}
        }
        self.assertEqual(tuple(metadata["nominal_labels"]), NOMINAL_LABELS)
        self.assertEqual(tuple(metadata["freq_keys"]), FREQUENCY_KEYS)

    def test_no_location_or_raw_input_arguments_in_production_logging(self):
        sensitive = {"lat", "lon", "latitude", "longitude", "raw", "line", "msg"}
        sources = list(ROOT.glob("*.py"))
        for folder in ("geolocation", "hardware", "services", "ui", "utils", "core", "config"):
            sources.extend((ROOT / folder).glob("*.py"))
        for source in sources:
            for node in ast.walk(ast.parse(source.read_text(encoding="utf-8"))):
                if not isinstance(node, ast.Call) or not isinstance(node.func, ast.Attribute):
                    continue
                if node.func.attr not in {
                    "info",
                    "debug",
                    "warning",
                    "error",
                    "exception",
                    "critical",
                }:
                    continue
                arguments = ast.Module(body=node.args, type_ignores=[])
                names = {n.id for n in ast.walk(arguments) if isinstance(n, ast.Name)}
                with self.subTest(file=source.name, line=node.lineno):
                    self.assertFalse(names & sensitive)

    def test_all_pins_and_firmware_executable_tokens_unchanged(self):
        edge = (ROOT / "edge.cpp").read_text(encoding="utf-8")
        pins = {
            k: int(v)
            for k, v in re.findall(
                r"^#define\s+(I2C_SDA|I2C_SCL|I2S_WS|I2S_SCK|I2S_SD|RXD2|TXD2|BTN_UP|BTN_DOWN)\s+(\d+)",
                edge,
                re.M,
            )
        }
        self.assertEqual(pins, BASELINE["pins"])
        code = re.sub(r"/\*.*?\*/|//[^\n]*", "", edge, flags=re.S)
        tokens = re.findall(r'"(?:\\.|[^"\\])*"|\w+|[^\s]', code)
        digest = hashlib.sha256("\n".join(tokens).encode()).hexdigest()
        self.assertEqual(digest, BASELINE["firmware_token_sha256"])

    def test_original_config_expressions_unchanged(self):
        tree = ast.parse((ROOT / "main.py").read_text(encoding="utf-8"))
        current = {
            n.targets[0].id: ast.dump(n.value, include_attributes=False)
            for n in tree.body
            if isinstance(n, ast.Assign)
            and isinstance(n.targets[0], ast.Name)
            and n.targets[0].id.isupper()
        }
        for name, expression in BASELINE["python_constants"].items():
            with self.subTest(name=name):
                self.assertEqual(current[name], expression)

    def test_original_function_signatures_remain_accessible(self):
        modules = {
            "main.py": main,
            "octave_filter.py": octave_filter,
            "penjumlahan_log.py": penjumlahan_log,
        }
        for module, signatures in BASELINE["signatures"].items():
            for name, signature in signatures.items():
                obj = modules[module]
                for part in name.split("."):
                    obj = getattr(obj, part)
                import textwrap

                node = ast.parse(textwrap.dedent(inspect.getsource(obj))).body[0]
                with self.subTest(module=module, name=name):
                    self.assertEqual(ast.dump(node.args, include_attributes=False), signature)

    def test_hardware_assets_unchanged(self):
        for path, digest in BASELINE["hardware_assets"].items():
            with self.subTest(path=path):
                self.assertEqual(
                    hashlib.sha256((ROOT.parent / path).read_bytes()).hexdigest(), digest
                )

    def test_frame_layout(self):
        self.assertEqual(main.HEADER_FMT, "<II5f")
        self.assertEqual(main.HEADER_SIZE, 28)
        self.assertEqual(main.FRAME_SIZE, 24032)

    def test_ring_buffer_wrap_without_overflow(self):
        ring = main.RingBuffer(8)
        ring.extend(b"abcdef")
        ring.consume(4)
        ring.extend(b"ghij")
        self.assertEqual(ring.get_bytes(6), b"efghij")
        self.assertEqual(ring.find(b"hi"), 3)

    def test_gps_state_roundtrip(self):
        array, lock, timestamp = main.make_gps_state()
        self.assertEqual(main.gps_get(array, lock), (0.0, 0.0, False))
        # Synthetic test-only values, never a production fallback.
        main.gps_set(array, lock, timestamp, 12.5, -45.25)
        self.assertEqual(main.gps_get(array, lock), (12.5, -45.25, True))
        self.assertGreater(timestamp.value, 0)

    def test_energy_average_and_decibel_sum(self):
        import numpy as np

        self.assertAlmostEqual(float(main._leq_average(np.array([60.0, 60.0]), 2)), 60.0)
        self.assertAlmostEqual(
            float(penjumlahan_log.hitung_total_desibel([60.0, 60.0])), 63.01029995663981
        )

    def test_filter_bank_shape(self):
        bank = main.OctaveFilterBank(
            main.SAMPLE_RATE, main.OCTAVE_FRACTION, main.OCTAVE_ORDER, main.FREQ_LIMITS
        )
        self.assertEqual(len(bank.freq), 31)
        self.assertEqual(len(bank.freq), len(main.A_WEIGHTING_CORRECTIONS))


if __name__ == "__main__":
    unittest.main()
