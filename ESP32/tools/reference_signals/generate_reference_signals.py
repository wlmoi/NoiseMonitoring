#!/usr/bin/env python3
"""
SUARA Deterministic Acoustic Reference Signal Generator (24-bit PCM @ 48 kHz)
=============================================================================
Generates verified synthetic acoustic reference signals in `ESP32/reference_signals/`
using exact AES17 sine-wave dBFS scaling matching nominal INMP441 sensitivity
(-26.0 dBFS RMS = 94.0 dB SPL at 1 kHz, FS_peak = 2^23, FS_rms = 2^23 / sqrt(2)).

IMPORTANT: Digital playback amplitude through an uncalibrated speaker does NOT
establish a known physical SPL; these files are for digital DSP verification,
golden-reference cross-checking, and guided SLM-assisted acoustic playback!
"""

from __future__ import annotations

import json
import math
import struct
from pathlib import Path
from typing import Dict, List

import numpy as np

FS = 48000
P0 = 20.0e-6
FS_PEAK = float(1 << 23)  # 8388608.0
SENS_DBFS = -26.0
REF_SPL_DB = 94.0
# Pa per normalized sample unit (x_norm = pcm24 / 2^23)
PA_PER_NORM = (P0 * (10.0 ** (REF_SPL_DB / 20.0))) / ((10.0 ** (SENS_DBFS / 20.0)) / math.sqrt(2.0))


def write_pcm24_wav(path: Path, x_norm: np.ndarray, fs: int = FS) -> None:
    """Write mono signed 24-bit little-endian PCM WAV file (144,000 B/s at 48 kHz)."""
    clipped = np.clip(x_norm, -1.0, (FS_PEAK - 1.0) / FS_PEAK)
    ints = np.rint(clipped * FS_PEAK).astype(np.int32)
    ints = np.clip(ints, -(1 << 23), (1 << 23) - 1)

    # Pack 3 bytes little-endian per sample
    b = bytearray(len(ints) * 3)
    for idx, val in enumerate(ints.tolist()):
        u = val & 0xFFFFFF
        o = idx * 3
        b[o] = u & 0xFF
        b[o + 1] = (u >> 8) & 0xFF
        b[o + 2] = (u >> 16) & 0xFF

    data_size = len(b)
    riff_size = 36 + data_size
    byte_rate = fs * 3
    block_align = 3

    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("wb") as f:
        f.write(b"RIFF")
        f.write(struct.pack("<I", riff_size))
        f.write(b"WAVE")
        f.write(b"fmt ")
        f.write(struct.pack("<IHHIIHH", 16, 1, 1, fs, byte_rate, block_align, 24))
        f.write(b"data")
        f.write(struct.pack("<I", data_size))
        f.write(b)


def spl_to_norm_rms(spl_db: float) -> float:
    p_rms = P0 * (10.0 ** (spl_db / 20.0))
    return p_rms / PA_PER_NORM


def make_sine(freq_hz: float, spl_db: float, duration_s: float) -> np.ndarray:
    n = int(round(duration_s * FS))
    t = np.arange(n, dtype=np.float64) / FS
    peak_norm = spl_to_norm_rms(spl_db) * math.sqrt(2.0)
    return peak_norm * np.sin(2.0 * math.pi * freq_hz * t)


def make_white_noise(spl_db: float, duration_s: float, seed: int = 42) -> np.ndarray:
    rng = np.random.default_rng(seed)
    n = int(round(duration_s * FS))
    x = rng.standard_normal(n)
    x = x - np.mean(x)
    x = x / np.sqrt(np.mean(x * x))
    return x * spl_to_norm_rms(spl_db)


def make_pink_noise(spl_db: float, duration_s: float, seed: int = 123) -> np.ndarray:
    rng = np.random.default_rng(seed)
    n = int(round(duration_s * FS))
    white = rng.standard_normal(n)
    spec = np.fft.rfft(white)
    freqs = np.fft.rfftfreq(n, d=1.0 / FS)
    scale = np.ones_like(freqs)
    mask = freqs >= 20.0
    scale[mask] = 1.0 / np.sqrt(freqs[mask])
    scale[~mask] = 0.0
    pink = np.fft.irfft(spec * scale, n=n)
    pink = pink - np.mean(pink)
    pink = pink / np.sqrt(np.mean(pink * pink))
    return pink * spl_to_norm_rms(spl_db)


def make_multitone(freqs_hz: List[float], total_spl_db: float, duration_s: float) -> np.ndarray:
    n = int(round(duration_s * FS))
    t = np.arange(n, dtype=np.float64) / FS
    per_tone_peak = spl_to_norm_rms(total_spl_db) * math.sqrt(2.0 / len(freqs_hz))
    x = np.zeros(n, dtype=np.float64)
    for idx, f in enumerate(freqs_hz):
        # Spread phases to avoid excessive crest factor
        phase = (math.pi * idx * idx) / len(freqs_hz)
        x += per_tone_peak * np.sin(2.0 * math.pi * f * t + phase)
    return x


def make_impulse_burst(freq_hz: float, burst_spl_db: float, duration_s: float, duty: float = 0.1) -> np.ndarray:
    n = int(round(duration_s * FS))
    t = np.arange(n, dtype=np.float64) / FS
    peak_norm = spl_to_norm_rms(burst_spl_db) * math.sqrt(2.0)
    gate = ((t % 1.0) < duty).astype(np.float64)
    return gate * peak_norm * np.sin(2.0 * math.pi * freq_hz * t)


def make_log_sweep(f_start: float, f_end: float, spl_db: float, duration_s: float) -> np.ndarray:
    n = int(round(duration_s * FS))
    t = np.arange(n, dtype=np.float64) / FS
    k = math.log(f_end / f_start) / duration_s
    phase = 2.0 * math.pi * f_start * (np.exp(k * t) - 1.0) / k
    peak_norm = spl_to_norm_rms(spl_db) * math.sqrt(2.0)
    return peak_norm * np.sin(phase)


def main() -> None:
    out_dir = Path(__file__).resolve().parents[2] / "reference_signals"
    out_dir.mkdir(parents=True, exist_ok=True)

    # Keep generated WAV files compact (2-3 s each) so repo & archive stay lean while
    # exceeding filter settling (1 s) + full 1 s integration window!
    signals = [
        ("sine_1khz_94db.wav", "1 kHz reference tone at 94.0 dB SPL (-26.0 dBFS AES17)",
         make_sine(1000.0, 94.0, 3.0), {"type": "sine", "freq_hz": 1000.0, "expected_lzeq_db": 94.0}),
        ("sine_1khz_100db.wav", "1 kHz reference tone at 100.0 dB SPL (+6.0206 dB pressure doubling check)",
         make_sine(1000.0, 100.0206, 2.0), {"type": "sine", "freq_hz": 1000.0, "expected_lzeq_db": 100.0206}),
        ("sine_100hz_94db.wav", "100 Hz tone at 94.0 dB SPL (A-weighting = -19.14 dB, C-weighting = -0.30 dB)",
         make_sine(100.0, 94.0, 3.0), {"type": "sine", "freq_hz": 100.0, "expected_lzeq_db": 94.0}),
        ("sine_4khz_94db.wav", "4 kHz tone at 94.0 dB SPL (A-weighting = +0.96 dB, C-weighting = -0.85 dB)",
         make_sine(4000.0, 94.0, 2.0), {"type": "sine", "freq_hz": 4000.0, "expected_lzeq_db": 94.0}),
        ("white_noise_80db.wav", "Bandlimited white noise at 80.0 dB SPL Z-weighted",
         make_white_noise(80.0, 3.0, seed=42), {"type": "white_noise", "expected_lzeq_db": 80.0}),
        ("pink_noise_80db.wav", "Pink noise (20 Hz - 24 kHz) at 80.0 dB SPL Z-weighted (flat 1/3-oct energy)",
         make_pink_noise(80.0, 3.0, seed=123), {"type": "pink_noise", "expected_lzeq_db": 80.0}),
        ("multitone_5freq_85db.wav", "5-frequency multitone (125, 500, 1000, 4000, 8000 Hz) at 85.0 dB SPL",
         make_multitone([125.0, 500.0, 1000.0, 4000.0, 8000.0], 85.0, 3.0),
         {"type": "multitone", "freqs_hz": [125.0, 500.0, 1000.0, 4000.0, 8000.0], "expected_lzeq_db": 85.0}),
        ("impulse_burst_1khz_100db.wav", "100 ms 1 kHz burst per second at 100 dB SPL (Leq = 90.0 dB SPL, high crest)",
         make_impulse_burst(1000.0, 100.0, 3.0, duty=0.1),
         {"type": "impulse_burst", "freq_hz": 1000.0, "duty": 0.1, "expected_lzeq_db": 90.0}),
        ("log_sweep_20_20k_80db.wav", "Logarithmic sine sweep 20 Hz -> 20 kHz at 80.0 dB SPL",
         make_log_sweep(20.0, 20000.0, 80.0, 3.0),
         {"type": "log_sweep", "f_start_hz": 20.0, "f_end_hz": 20000.0, "expected_lzeq_db": 80.0}),
        ("silence_digital_zero.wav", "Exact digital zero silence (must output NAN/invalid, never fake 0.0 or 14.9 dB)",
         np.zeros(2 * FS, dtype=np.float64), {"type": "silence", "expected_lzeq_db": None}),
    ]

    manifest_entries: List[Dict] = []
    for fname, desc, sig, meta in signals:
        out_path = out_dir / fname
        write_pcm24_wav(out_path, sig, FS)
        rms_norm = float(np.sqrt(np.mean(sig * sig))) if len(sig) > 0 else 0.0
        dbfs_rms = 20.0 * math.log10(rms_norm * math.sqrt(2.0)) if rms_norm > 1e-15 else None
        manifest_entries.append({
            "filename": fname,
            "description": desc,
            "sample_rate_hz": FS,
            "bit_depth": 24,
            "channels": 1,
            "duration_s": round(len(sig) / FS, 4),
            "dbfs_aes17_rms": round(dbfs_rms, 4) if dbfs_rms is not None else None,
            **meta,
        })

    manifest = {
        "schema_version": 1,
        "sample_rate_hz": FS,
        "nominal_sensitivity_dbfs_at_94db": SENS_DBFS,
        "pa_per_norm_unit": PA_PER_NORM,
        "warning": "Digital playback amplitude does not establish a known physical SPL.",
        "signals": manifest_entries,
    }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"Generated {len(signals)} PCM24 48 kHz reference WAV files in {out_dir}")


if __name__ == "__main__":
    main()
