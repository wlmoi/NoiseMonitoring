#!/usr/bin/env python3
"""
SUARA Independent Python/SciPy Golden-Reference Acoustic Metrology Evaluator
============================================================================
Reads the PCM24 48 kHz WAV files in `ESP32/reference_signals/`, runs an
independent high-precision double-precision SciPy reference implementation of:
  - PCM24 exact sign-extension & AES17 sensitivity conversion
  - Continuous DC blocker + independent broadband A, C, and Z weighting
  - Post-settling (skipping first 1.0 s) exact Leq (LAeq, LZeq, LCeq, LAE)
  - Exponential Fast (125 ms) & Slow (1 s) levels + LCpeak
  - 31-band multirate 1/3-octave spectrum
  - 4096-pt Hann FFT dominant peak & frequency

Outputs:
  - ESP32/tools/golden_reference/golden_reference_results.json
  - ESP32/tools/golden_reference/golden_reference_results.csv
"""

from __future__ import annotations

import csv
import json
import math
import struct
import sys
from pathlib import Path
from typing import Dict, List, Optional

import numpy as np
from scipy import signal

# Reuse exact IEC reference formulas & filter designs from coefficient_generation
COEFF_DIR = Path(__file__).resolve().parents[1] / "coefficient_generation"
sys.path.insert(0, str(COEFF_DIR))
import design_filters as df  # noqa: E402

FS = 48000
P0 = 20.0e-6
P0_SQ = P0 * P0
FS_PEAK = float(1 << 23)
PA_PER_NORM = (P0 * (10.0 ** (94.0 / 20.0))) / ((10.0 ** (-26.0 / 20.0)) / math.sqrt(2.0))


def read_pcm24_wav(path: Path) -> np.ndarray:
    """Read mono 24-bit PCM WAV into normalized float64 [-1, +1)."""
    raw = path.read_bytes()
    if raw[:4] != b"RIFF" or raw[8:12] != b"WAVE":
        raise ValueError(f"Invalid WAV header in {path}")
    pos = 12
    data_bytes = b""
    while pos + 8 <= len(raw):
        cid = raw[pos : pos + 4]
        csz = struct.unpack_from("<I", raw, pos + 4)[0]
        pos += 8
        if cid == b"data":
            data_bytes = raw[pos : pos + csz]
            break
        pos += csz + (csz & 1)

    n = len(data_bytes) // 3
    arr = np.empty(n, dtype=np.int32)
    for i in range(n):
        b0 = data_bytes[3 * i]
        b1 = data_bytes[3 * i + 1]
        b2 = data_bytes[3 * i + 2]
        val = b0 | (b1 << 8) | (b2 << 16)
        if val & 0x800000:
            val -= 0x1000000
        arr[i] = val
    return arr.astype(np.float64) / FS_PEAK


def safe_db_ms(ms_pa2: float) -> Optional[float]:
    if not math.isfinite(ms_pa2) or ms_pa2 <= 1e-30:
        return None
    return 10.0 * math.log10(ms_pa2 / P0_SQ)


def safe_db_peak(pk_pa: float) -> Optional[float]:
    if not math.isfinite(pk_pa) or pk_pa <= 1e-15:
        return None
    return 20.0 * math.log10(pk_pa / P0)


def exp_time_weight_end(p: np.ndarray, tau_s: float) -> float:
    alpha = math.exp(-1.0 / (FS * tau_s))
    b = [1.0 - alpha]
    a = [1.0, -alpha]
    ms = signal.lfilter(b, a, p * p)
    return float(ms[-1])


def evaluate_signal(
    x_norm: np.ndarray,
    dc_sos: np.ndarray,
    a_sos: np.ndarray,
    c_sos: np.ndarray,
    decim_sos: np.ndarray,
    bands_meta: List[Dict],
    bands_sos: List[np.ndarray],
) -> Dict:
    # Signal conditioning: DC blocker + single sensitivity gain
    p_z = signal.sosfilt(dc_sos, x_norm) * PA_PER_NORM
    p_a = signal.sosfilt(a_sos, p_z)
    p_c = signal.sosfilt(c_sos, p_z)

    # Skip first 1.0 s for filter settling
    skip = min(FS, len(p_z) // 2)
    pz_eval = p_z[skip:]
    pa_eval = p_a[skip:]
    pc_eval = p_c[skip:]

    lzeq = safe_db_ms(float(np.mean(pz_eval * pz_eval)))
    laeq = safe_db_ms(float(np.mean(pa_eval * pa_eval)))
    lceq = safe_db_ms(float(np.mean(pc_eval * pc_eval)))
    lae = safe_db_ms(float(np.sum(pa_eval * pa_eval) / FS))
    lc_peak = safe_db_peak(float(np.max(np.abs(pc_eval))))

    laf_end = safe_db_ms(exp_time_weight_end(p_a, 0.125))
    las_end = safe_db_ms(exp_time_weight_end(p_a, 1.000))

    # Multirate 31-band 1/3-octave levels (continuous across full record, evaluated post-skip)
    stages = [p_z]
    for _ in range(6):
        filt = signal.sosfilt(decim_sos, stages[-1])
        stages.append(filt[::2])

    band_levels: List[Optional[float]] = []
    for meta, sos in zip(bands_meta, bands_sos):
        st = meta["decimation_stage"]
        sig_s = stages[st]
        y = signal.sosfilt(sos, sig_s)
        sk_s = min(int(meta["stage_fs_hz"]), len(y) // 2)
        y_eval = y[sk_s:]
        band_levels.append(safe_db_ms(float(np.mean(y_eval * y_eval))))

    # 4096-pt Hann FFT on last 4096 samples
    fft_n = 4096
    seg = pz_eval[-fft_n:] if len(pz_eval) >= fft_n else np.pad(pz_eval, (0, fft_n - len(pz_eval)))
    win = np.hanning(fft_n + 1)[:-1]
    spec = np.fft.rfft(seg * win)
    mags = np.abs(spec)
    rms_bins = np.sqrt(2.0) * mags / np.sum(win)
    rms_bins[0] = mags[0] / np.sum(win)
    rms_bins[-1] = mags[-1] / np.sum(win)
    peak_bin = int(np.argmax(rms_bins[1:]) + 1)
    peak_freq = peak_bin * (FS / fft_n)
    peak_spl = safe_db_peak(float(rms_bins[peak_bin]))

    def r4(v: Optional[float]) -> Optional[float]:
        return round(v, 4) if v is not None else None

    return {
        "lzeq_db": r4(lzeq),
        "laeq_db": r4(laeq),
        "lceq_db": r4(lceq),
        "lae_eval_window_db": r4(lae),
        "laf_end_db": r4(laf_end),
        "las_end_db": r4(las_end),
        "lc_peak_db": r4(lc_peak),
        "fft_peak_freq_hz": round(peak_freq, 3) if peak_spl is not None else None,
        "fft_peak_spl_db": r4(peak_spl),
        "octave_bands_z_db": [r4(v) for v in band_levels],
    }


def main() -> None:
    esp32_root = Path(__file__).resolve().parents[2]
    ref_dir = esp32_root / "reference_signals"
    out_dir = Path(__file__).resolve().parent

    manifest = json.loads((ref_dir / "manifest.json").read_text(encoding="utf-8"))

    dc_sos = df.design_dc_blocker(FS, fc_hz=3.0)
    a_sos = df.design_a_weighting_sos(FS)
    c_sos = df.design_c_weighting_sos(FS)
    decim_sos = df.design_decimator_sos()
    bands_meta, bands_sos = df.design_octave_bank(decim_sos)

    results = []
    for entry in manifest["signals"]:
        wav_path = ref_dir / entry["filename"]
        x_norm = read_pcm24_wav(wav_path)
        metrics = evaluate_signal(x_norm, dc_sos, a_sos, c_sos, decim_sos, bands_meta, bands_sos)
        results.append({
            "filename": entry["filename"],
            "type": entry["type"],
            "expected_lzeq_db": entry.get("expected_lzeq_db"),
            **metrics,
        })

    out_json = out_dir / "golden_reference_results.json"
    out_json.write_text(
        json.dumps({"sample_rate_hz": FS, "pa_per_norm_unit": PA_PER_NORM, "results": results}, indent=2),
        encoding="utf-8",
    )

    out_csv = out_dir / "golden_reference_results.csv"
    with out_csv.open("w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow([
            "filename", "type", "expected_lzeq_db",
            "lzeq_db", "laeq_db", "lceq_db", "laf_end_db", "las_end_db", "lc_peak_db",
            "fft_peak_freq_hz", "fft_peak_spl_db"
        ])
        for r in results:
            w.writerow([
                r["filename"], r["type"], r["expected_lzeq_db"],
                r["lzeq_db"], r["laeq_db"], r["lceq_db"],
                r["laf_end_db"], r["las_end_db"], r["lc_peak_db"],
                r["fft_peak_freq_hz"], r["fft_peak_spl_db"]
            ])

    print("=== Golden Reference Evaluation Summary ===")
    for r in results:
        print(
            f"  {r['filename']:30s} | LZeq={str(r['lzeq_db']):>8s} | LAeq={str(r['laeq_db']):>8s} | "
            f"LCeq={str(r['lceq_db']):>8s} | LCpk={str(r['lc_peak_db']):>8s} | FFT={str(r['fft_peak_freq_hz']):>8s} Hz"
        )


if __name__ == "__main__":
    main()
