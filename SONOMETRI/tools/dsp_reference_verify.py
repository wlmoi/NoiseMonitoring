#!/usr/bin/env python3
"""
SONOMETRI V1 — Independent Python/SciPy Reference DSP Verifier.

Independently implements every equation from SONOMETRI/DSP_MATEMATIS.md:
  1. 32-bit I2S -> signed 24-bit unpack (>> 8) & normalization x[n] = s[n] / 2^23
  2. DC EMA correction (alpha = 0.0005) + HPF14 2-SOS Butterworth
  3. Acoustic pressure conversion p_z[n] = K_cal * x_h[n] (Pa)
  4. IEC 61672-1 A-weighting 4-SOS digital filter + frequency response audit
  5. Energy accumulation 125 ms (6,000 samples) -> 10 s (80 blocks = 480,000 samples)
  6. 4096-point Hann FFT aggregated 10 s PSD + prominence peak selector

Tolerances are pre-declared before executing any test vector.
Writes evidence to:
  - SONOMETRI/evidence/dsp_host_test_results.csv
  - SONOMETRI/evidence/dsp_host_test_results.json
"""

from __future__ import annotations

import csv
import json
import math
from pathlib import Path
from typing import Dict, List, Tuple

import numpy as np
from scipy import signal

FS = 48000.0
P0 = 20.0e-6
P0_SQ = P0 * P0
NORM_RMS_1PA = 10.0 ** (-26.0 / 20.0)
K_NOM = 1.0 / NORM_RMS_1PA
CLIP_THRESH_24 = 8388000
FFT_N = 4096
SAMPLES_125MS = 6000
BLOCKS_10S = 80
SAMPLES_10S = SAMPLES_125MS * BLOCKS_10S

# Exact SOS coefficients from verified V7 & SONOMETRI DSP_MATEMATIS.md
HP14_SOS = np.array([
    [9.983089268e-01, -1.996617854e+00, 9.983089268e-01, 1.0, -1.996616177e+00, 9.966195300e-01],
    [9.992983488e-01, -1.998596698e+00, 9.992983488e-01, 1.0, -1.998595020e+00, 9.985983757e-01],
], dtype=np.float64)

A_WEIGHT_SOS = np.array([
    [5.913312743e-01, -1.182662549e+00, 5.913312743e-01, 1.0, -1.893870495e+00, 8.951597691e-01],
    [1.000000000e+00, -2.000000000e+00, 1.000000000e+00, 1.0, -1.994614456e+00, 9.946217070e-01],
    [1.000000000e+00,  6.520365440e-01, 6.062256460e-02, 1.0, -3.605833046e-01, 2.728878163e-02],
    [1.000000000e+00,  1.158018965e-01, 0.000000000e+00, 1.0,  4.258808623e-01, 0.000000000e+00],
], dtype=np.float64)

# Pre-declared tolerances (established BEFORE test execution)
PREDECLARED_TOLERANCES: Dict[str, Tuple[float, str]] = {
    "R_AW_DIGITAL_CURVE":  (0.05, "IEC 61672-1 digital 4-SOS A-weighting vs analytical 20 Hz..20 kHz (dB)"),
    "R_UNPACK_24BIT":      (0.0,  "Bit-exact signed 24-bit extraction from 32-bit I2S frame"),
    "R_1PA_9398DB":        (0.10, "1 Pa RMS sine @ 1 kHz steady-state LAeq/LZeq vs 93.98 dB SPL (dB)"),
    "R_HALF_AMP_M602DB":   (0.02, "Half-amplitude linearity delta vs -6.0206 dB (dB)"),
    "R_5S60_5S70_6740DB":  (0.10, "Energy-averaged 5s 60 dB + 5s 70 dB vs 67.4036 dB (dB)"),
    "R_DC_REJECTION":      (15.0, "Max residual LZeq after DC EMA + HPF14 on 0.25 FS DC step (dBZ)"),
    "R_IMPULSE_ENERGY":    (0.50, "Parseval-consistent finite energy on single-sample impulse (dB)"),
    "R_FLOOR_SILENCE":     (-19.0,"Upper bound for silence floor and UNKNOWN dominant Hz"),
    "R_CLIPPING_DETECT":   (0.0,  "Exact clipping flag detection for |s24| >= 8,388,000"),
    "R_TONE_1000HZ":       (12.0, "Dominant Hz within 1 FFT bin (11.72 Hz) & A-weight within 0.15 dB"),
    "R_TONE_2500HZ":       (12.0, "Dominant Hz within 1 FFT bin (11.72 Hz) & A-weight within 0.15 dB"),
    "R_TONE_5000HZ":       (12.0, "Dominant Hz within 1 FFT bin (11.72 Hz) & A-weight within 0.15 dB"),
    "R_MULTITONE":         (12.0, "Strongest A-weighted tone selected (2500 Hz, NOT mean 1750 Hz)"),
    "R_WHITE_NOISE":       (0.50, "Broadband white noise LZeq within 0.5 dB and dom_hz == UNKNOWN"),
    "R_PINK_NOISE":        (0.80, "Broadband pink noise dom_hz == UNKNOWN and finite LAeq < LZeq"),
}


def iec_a_weight_db(f_hz: np.ndarray) -> np.ndarray:
    f = np.maximum(np.asarray(f_hz, dtype=np.float64), 1.0)
    f2 = f * f
    c1, c2, c3, c4 = 20.598997**2, 107.65265**2, 737.86223**2, 12194.217**2
    num = c4 * f2 * f2
    den = (f2 + c1) * np.sqrt((f2 + c2) * (f2 + c3)) * (f2 + c4)
    ra = num / den
    return 20.0 * np.log10(ra) + 2.0


def quantize_i2s32(x_norm: np.ndarray) -> np.ndarray:
    xc = np.clip(x_norm, -1.0, 0.9999998)
    s24 = np.rint(xc * 8388608.0).astype(np.int64)
    return (s24 << 8).astype(np.int32)


def run_dsp_pipeline(raw_i2s32: np.ndarray) -> dict:
    s24 = (raw_i2s32.astype(np.int64) >> 8)
    clips = int(np.sum(np.abs(s24) >= CLIP_THRESH_24))
    x = s24.astype(np.float64) / 8388608.0

    # Exact V7 DC EMA: d[n] = (1 - 0.0005)*d[n-1] + 0.0005*x[n], initialized at x[0]
    alpha = 0.0005
    b_dc = [alpha]
    a_dc = [1.0, -(1.0 - alpha)]
    zi = signal.lfilter_zi(b_dc, a_dc) * x[0]
    d_est, _ = signal.lfilter(b_dc, a_dc, x, zi=zi)
    x_dc = x - d_est

    x_hp = signal.sosfilt(HP14_SOS, x_dc)
    pz = K_NOM * x_hp
    pa = signal.sosfilt(A_WEIGHT_SOS, pz)

    # Evaluate final 10-second steady-state window (last 480,000 samples)
    pz_win = pz[-SAMPLES_10S:]
    pa_win = pa[-SAMPLES_10S:]
    laeq = 10.0 * math.log10(max(float(np.mean(pa_win * pa_win)) / P0_SQ, 1e-12))
    lzeq = 10.0 * math.log10(max(float(np.mean(pz_win * pz_win)) / P0_SQ, 1e-12))

    # Aggregated 4096-pt Hann FFT across 80 blocks (taking trailing 4096 samples of each 6000-sample block)
    hann = 0.5 * (1.0 - np.cos(2.0 * np.pi * np.arange(FFT_N) / (FFT_N - 1)))
    psd_sum = np.zeros(FFT_N // 2 + 1, dtype=np.float64)
    scale_sq = 2.0 / (0.375 * FFT_N * FFT_N)
    for blk in range(BLOCKS_10S):
        end = (blk + 1) * SAMPLES_125MS
        seg = pz_win[end - FFT_N:end]
        seg = (seg - np.mean(seg)) * hann
        spec = np.fft.rfft(seg)
        psd_sum += (spec.real**2 + spec.imag**2) * scale_sq
    psd_avg = psd_sum / BLOCKS_10S

    freqs = np.arange(FFT_N // 2 + 1) * (FS / FFT_N)
    aw_lin2 = 10.0 ** (iec_a_weight_db(freqs) / 10.0)
    bmin, bmax = 2, 1706
    sa = psd_avg[bmin:bmax + 1] * aw_lin2[bmin:bmax + 1]
    best_rel = int(np.argmax(sa))
    best_bin = bmin + best_rel
    best_sa = float(sa[best_rel])

    bins_db = 10.0 * np.log10(np.maximum(sa / P0_SQ, 1e-18))
    median_db = float(np.median(bins_db))
    peak_db = 10.0 * math.log10(max(best_sa / P0_SQ, 1e-18))
    prom_med = peak_db - median_db

    # Local contrast excluding +/- 3 bins around peak
    lo = max(bmin, best_bin - 18)
    hi = min(bmax, best_bin + 18)
    local_vals = [
        psd_avg[b] * aw_lin2[b]
        for b in range(lo, hi + 1)
        if not (best_bin - 3 <= b <= best_bin + 3)
    ]
    local_avg = float(np.mean(local_vals)) if local_vals else 0.0
    local_snr = 10.0 * math.log10((best_sa / (local_avg + 1e-24)) + 1e-12)

    tone_spl = 10.0 * math.log10(
        max((psd_avg[best_bin - 1] + psd_avg[best_bin] + psd_avg[best_bin + 1]) / P0_SQ, 1e-18)
    )
    if tone_spl >= 25.0 and prom_med >= 6.0 and local_snr >= 6.0 and bmin < best_bin < bmax:
        lm = math.log(max(psd_avg[best_bin - 1], 1e-24))
        l0 = math.log(max(psd_avg[best_bin], 1e-24))
        lp = math.log(max(psd_avg[best_bin + 1], 1e-24))
        denom = lm - 2.0 * l0 + lp
        delta = np.clip(0.5 * (lm - lp) / denom, -0.5, 0.5) if abs(denom) > 1e-6 else 0.0
        dom_hz: float | str = round((best_bin + float(delta)) * (FS / FFT_N), 2)
    else:
        dom_hz = "UNKNOWN"

    return {
        "laeq_10s_dba": laeq,
        "lzeq_10s_dbz": lzeq,
        "dom_hz": dom_hz,
        "clips": clips,
        "prom_med_db": prom_med,
        "local_snr_db": local_snr,
    }


def make_sine(freq_hz: float, spl_db: float, dur_s: float) -> np.ndarray:
    t = np.arange(int(round(dur_s * FS)), dtype=np.float64) / FS
    p_rms = P0 * (10.0 ** (spl_db / 20.0))
    amp = math.sqrt(2.0) * p_rms * NORM_RMS_1PA
    return quantize_i2s32(amp * np.sin(2.0 * np.pi * freq_hz * t))


def make_pink_noise(rng: np.random.Generator, spl_db: float, dur_s: float) -> np.ndarray:
    n = int(round(dur_s * FS))
    white = rng.standard_normal(n)
    # 1/f spectral shaping in frequency domain (seeded, deterministic)
    spec = np.fft.rfft(white)
    freqs = np.fft.rfftfreq(n, d=1.0 / FS)
    scale_f = np.ones_like(freqs)
    mask = freqs >= 20.0
    scale_f[mask] = 1.0 / np.sqrt(freqs[mask])
    scale_f[~mask] = 0.0
    pink = np.fft.irfft(spec * scale_f, n=n)
    pink = pink / np.sqrt(np.mean(pink * pink))
    p_rms = P0 * (10.0 ** (spl_db / 20.0))
    return quantize_i2s32(pink * p_rms * NORM_RMS_1PA)


def main() -> None:
    rows: List[dict] = []

    def add_row(tid: str, expected: str, actual: str, diff: str, passed: bool) -> None:
        tol_val, rationale = PREDECLARED_TOLERANCES[tid]
        rows.append({
            "test_id": tid,
            "expected": expected,
            "actual": actual,
            "diff": diff,
            "tolerance": str(tol_val),
            "rationale": rationale,
            "status": "LULUS" if passed else "GAGAL",
        })

    # 1. A-weighting digital filter curve audit (20 Hz .. 20 kHz)
    test_freqs = np.array([20, 31.5, 63, 125, 250, 500, 1000, 2000, 2500, 4000, 5000, 8000, 10000, 12500, 16000, 20000], dtype=np.float64)
    _, h = signal.sosfreqz(A_WEIGHT_SOS, worN=test_freqs, fs=FS)
    dig_db = 20.0 * np.log10(np.maximum(np.abs(h), 1e-12))
    ana_db = iec_a_weight_db(test_freqs)
    max_aw_err = float(np.max(np.abs(dig_db - ana_db)))
    add_row("R_AW_DIGITAL_CURVE", "0.0000 dB max err", f"{max_aw_err:.4f} dB", f"{max_aw_err:+.4f} dB", max_aw_err <= PREDECLARED_TOLERANCES["R_AW_DIGITAL_CURVE"][0])

    # 2. Unpack signed 24-bit
    raw_pair = np.array([0x7FFFFF00, -0x80000000], dtype=np.int64).astype(np.int32)
    unpacked = (raw_pair.astype(np.int64) >> 8)
    ok_u = (int(unpacked[0]) == 8388607) and (int(unpacked[1]) == -8388608)
    add_row("R_UNPACK_24BIT", "8388607,-8388608", f"{int(unpacked[0])},{int(unpacked[1])}", "0", ok_u)

    # 3. 1 Pa RMS (93.9794 dB) @ 1 kHz
    r_1pa = run_dsp_pipeline(make_sine(1000.0, 93.9794000867, 20.0))
    d_1pa = r_1pa["laeq_10s_dba"] - 93.9794
    add_row("R_1PA_9398DB", "93.98 dBA", f"{r_1pa['laeq_10s_dba']:.4f} dBA", f"{d_1pa:+.4f} dB", abs(d_1pa) <= PREDECLARED_TOLERANCES["R_1PA_9398DB"][0])

    # 4. Half amplitude (-6.0206 dB)
    r_half = run_dsp_pipeline(make_sine(1000.0, 93.9794000867 - 6.0205999133, 20.0))
    delta_half = r_half["laeq_10s_dba"] - r_1pa["laeq_10s_dba"]
    d_half = delta_half - (-6.0206)
    add_row("R_HALF_AMP_M602DB", "-6.0206 dB", f"{delta_half:.4f} dB", f"{d_half:+.4f} dB", abs(d_half) <= PREDECLARED_TOLERANCES["R_HALF_AMP_M602DB"][0])

    # 5. 5 s 60 dB + 5 s 70 dB => 67.4036 dB
    sig_two = np.concatenate([make_sine(1000.0, 60.0, 10.0), make_sine(1000.0, 60.0, 5.0), make_sine(1000.0, 70.0, 5.0)])
    r_two = run_dsp_pipeline(sig_two)
    exp_two = 10.0 * math.log10(0.5 * (10.0**6.0 + 10.0**7.0))
    d_two = r_two["laeq_10s_dba"] - exp_two
    add_row("R_5S60_5S70_6740DB", f"{exp_two:.4f} dBA", f"{r_two['laeq_10s_dba']:.4f} dBA", f"{d_two:+.4f} dB", abs(d_two) <= PREDECLARED_TOLERANCES["R_5S60_5S70_6740DB"][0])

    # 6. DC rejection
    r_dc = run_dsp_pipeline(quantize_i2s32(np.full(int(20 * FS), 0.25)))
    add_row("R_DC_REJECTION", "<15.0 dBZ, UNKNOWN", f"{r_dc['lzeq_10s_dbz']:.2f} dBZ, {r_dc['dom_hz']}", f"{r_dc['lzeq_10s_dbz']:.2f} dBZ", r_dc["lzeq_10s_dbz"] < 15.0 and r_dc["dom_hz"] == "UNKNOWN")

    # 7. Impulse finite energy check (Parseval)
    imp = np.zeros(int(20 * FS), dtype=np.float64)
    imp[int(12 * FS)] = 0.5
    r_imp = run_dsp_pipeline(quantize_i2s32(imp))
    # Analytical unfiltered impulse energy over 480,000 samples: 10*log10((0.5*K_NOM)^2 / 480000 / P0^2)
    exp_imp = 10.0 * math.log10(((0.5 * K_NOM) ** 2) / SAMPLES_10S / P0_SQ)
    d_imp = r_imp["lzeq_10s_dbz"] - exp_imp
    add_row("R_IMPULSE_ENERGY", f"{exp_imp:.2f} dBZ", f"{r_imp['lzeq_10s_dbz']:.2f} dBZ", f"{d_imp:+.2f} dB", abs(d_imp) <= PREDECLARED_TOLERANCES["R_IMPULSE_ENERGY"][0])

    # 8. Silence floor
    r_sil = run_dsp_pipeline(np.zeros(int(20 * FS), dtype=np.int32))
    add_row("R_FLOOR_SILENCE", "<=-19 dBA, UNKNOWN", f"{r_sil['laeq_10s_dba']:.2f} dBA, {r_sil['dom_hz']}", "0", r_sil["laeq_10s_dba"] <= -19.0 and r_sil["dom_hz"] == "UNKNOWN")

    # 9. Clipping detection
    r_clip = run_dsp_pipeline(make_sine(1000.0, 125.0, 10.0))
    add_row("R_CLIPPING_DETECT", "clips > 0", f"clips={r_clip['clips']}", "0", r_clip["clips"] > 0)

    # 10-12. Tones 1 kHz, 2.5 kHz, 5 kHz
    for tid, hz in [("R_TONE_1000HZ", 1000.0), ("R_TONE_2500HZ", 2500.0), ("R_TONE_5000HZ", 5000.0)]:
        rt = run_dsp_pipeline(make_sine(hz, 80.0, 20.0))
        exp_aw = float(iec_a_weight_db(np.array([hz]))[0])
        act_aw = rt["laeq_10s_dba"] - rt["lzeq_10s_dbz"]
        hz_err = abs(float(rt["dom_hz"]) - hz) if isinstance(rt["dom_hz"], (int, float)) else 99999.0
        aw_err = abs(act_aw - exp_aw)
        add_row(tid, f"{hz:.0f} Hz, dA={exp_aw:+.2f} dB", f"{rt['dom_hz']} Hz, dA={act_aw:+.2f} dB", f"{hz_err:.2f} Hz / {aw_err:.3f} dB", hz_err <= 12.0 and aw_err <= 0.15)

    # 13. Multi-tone (1 kHz 70 dB + 2.5 kHz 82 dB)
    t = np.arange(int(20 * FS), dtype=np.float64) / FS
    a1 = math.sqrt(2.0) * P0 * (10.0 ** (70.0 / 20.0)) * NORM_RMS_1PA
    a2 = math.sqrt(2.0) * P0 * (10.0 ** (82.0 / 20.0)) * NORM_RMS_1PA
    r_mt = run_dsp_pipeline(quantize_i2s32(a1 * np.sin(2.0 * np.pi * 1000.0 * t) + a2 * np.sin(2.0 * np.pi * 2500.0 * t)))
    mt_err = abs(float(r_mt["dom_hz"]) - 2500.0) if isinstance(r_mt["dom_hz"], (int, float)) else 99999.0
    add_row("R_MULTITONE", "2500 Hz", f"{r_mt['dom_hz']} Hz", f"{mt_err:.2f} Hz", mt_err <= 12.0)

    # 14. Seeded White Noise (seed=20261209)
    rng_w = np.random.default_rng(20261209)
    wn = rng_w.standard_normal(int(20 * FS))
    wn = wn / np.sqrt(np.mean(wn * wn)) * (P0 * (10.0 ** (75.0 / 20.0)) * NORM_RMS_1PA)
    r_wn = run_dsp_pipeline(quantize_i2s32(wn))
    d_wn = r_wn["lzeq_10s_dbz"] - 75.0
    add_row("R_WHITE_NOISE", "75.0 dBZ, UNKNOWN", f"{r_wn['lzeq_10s_dbz']:.2f} dBZ, {r_wn['dom_hz']}", f"{d_wn:+.2f} dB", abs(d_wn) <= 0.50 and r_wn["dom_hz"] == "UNKNOWN")

    # 15. Seeded Pink Noise (seed=20261210)
    rng_p = np.random.default_rng(20261210)
    r_pn = run_dsp_pipeline(make_pink_noise(rng_p, 75.0, 20.0))
    ok_pn = (r_pn["dom_hz"] == "UNKNOWN") and (r_pn["laeq_10s_dba"] < r_pn["lzeq_10s_dbz"])
    add_row("R_PINK_NOISE", "UNKNOWN, LA<LZ", f"LA={r_pn['laeq_10s_dba']:.2f}, LZ={r_pn['lzeq_10s_dbz']:.2f}, {r_pn['dom_hz']}", f"d={r_pn['laeq_10s_dba']-r_pn['lzeq_10s_dbz']:+.2f} dB", ok_pn)

    ev_dir = Path(__file__).resolve().parents[1] / "evidence"
    ev_dir.mkdir(parents=True, exist_ok=True)
    csv_path = ev_dir / "dsp_host_test_results.csv"
    json_path = ev_dir / "dsp_host_test_results.json"

    with csv_path.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=["test_id", "expected", "actual", "diff", "tolerance", "rationale", "status"])
        w.writeheader()
        w.writerows(rows)

    passed = sum(1 for r in rows if r["status"] == "LULUS")
    failed = len(rows) - passed
    report = {
        "suite": "SONOMETRI_V1_PYTHON_REFERENCE_DSP",
        "scope": "HOST_SYNTHETIC_VERIFICATION_ONLY (NOT_HARDWARE_SLM_CALIBRATION)",
        "total": len(rows),
        "passed": passed,
        "failed": failed,
        "results": rows,
    }
    json_path.write_text(json.dumps(report, indent=2), encoding="utf-8")

    print(f"=== Python/SciPy Reference DSP Verification: {passed}/{len(rows)} LULUS ({failed} GAGAL) ===")
    for r in rows:
        print(f"[{r['status']}] {r['test_id']:<20} | exp={r['expected']:<22} | act={r['actual']:<24} | diff={r['diff']}")
    if failed > 0:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
