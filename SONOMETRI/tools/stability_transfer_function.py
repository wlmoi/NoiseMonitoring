#!/usr/bin/env python3
"""
SONOMETRI V1 — Digital Transfer Function, Pole-Zero & BIBO Stability Auditor.

Verifies the exact IIR filter cascade executed on ESP32-S3 (sonometri_dsp.h) at Fs = 48 kHz
against TDK INMP441 datasheet acoustic band (60 Hz - 15 kHz) and IEC 61672-1 A-weighting:
  1. DC Blocker EMA: H_DC(z) = 0.9995 * (1 - z^-1) / (1 - 0.9995 z^-1)
  2. HPF14 4th-order Butterworth (2 SOS)
  3. IEC 61672-1 A-weighting (4 SOS)
  4. Cascaded Z-path: H_Z(z) = H_DC(z) * H_HP14(z)
  5. Cascaded A-path: H_A_tot(z) = H_DC(z) * H_HP14(z) * H_A(z)

Checks BOTH float64 (ideal) AND IEEE-754 float32 (exact ESP32-S3 FPU precision) pole radii
to guarantee strict BIBO stability (all |p_k| < 1.0) and finite impulse decay.

Outputs:
  - SONOMETRI/evidence/filter_stability_report.json
  - SONOMETRI/evidence/filter_stability_poles.csv
  - SONOMETRI/evidence/filter_stability_bode_pz.png
"""

from __future__ import annotations

import csv
import json
import math
from pathlib import Path
from typing import Dict, List

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from scipy import signal

FS = 48000.0
ALPHA_DC = 0.0005

# Exact SOS coefficients from SONOMETRI/firmware/SONOMETRI_V1/sonometri_dsp.h
DC_SOS = np.array([
    [1.0 - ALPHA_DC, -(1.0 - ALPHA_DC), 0.0, 1.0, -(1.0 - ALPHA_DC), 0.0],
], dtype=np.float64)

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


def iec_a_weight_db(f_hz: np.ndarray) -> np.ndarray:
    f = np.maximum(np.asarray(f_hz, dtype=np.float64), 1.0)
    f2 = f * f
    c1, c2, c3, c4 = 20.598997**2, 107.65265**2, 737.86223**2, 12194.217**2
    num = c4 * f2 * f2
    den = (f2 + c1) * np.sqrt((f2 + c2) * (f2 + c3)) * (f2 + c4)
    return 20.0 * np.log10(num / den) + 2.0


def analyze_sos_stage(name: str, sos_f64: np.ndarray) -> dict:
    sos_f32 = sos_f64.astype(np.float32).astype(np.float64)
    z64, p64, _ = signal.sos2zpk(sos_f64)
    _, p32, _ = signal.sos2zpk(sos_f32)

    r64 = np.abs(p64)
    r32 = np.abs(p32)
    max_r64 = float(np.max(r64))
    max_r32 = float(np.max(r32))
    margin_f64 = 1.0 - max_r64
    margin_f32 = 1.0 - max_r32

    # Impulse decay verification (2 seconds = 96,000 samples)
    imp = np.zeros(int(2 * FS), dtype=np.float32)
    imp[0] = 1.0
    h_imp = signal.sosfilt(sos_f32.astype(np.float32), imp)
    tail_peak = float(np.max(np.abs(h_imp[-4800:])))  # last 100 ms of 2 s impulse
    energy_l1 = float(np.sum(np.abs(h_imp)))
    bibo_stable = (max_r64 < 1.0) and (max_r32 < 1.0) and math.isfinite(energy_l1)

    poles_rows = []
    for idx, (p6, p3) in enumerate(zip(p64, p32), start=1):
        poles_rows.append({
            "stage": name,
            "pole_idx": idx,
            "real_f64": round(float(np.real(p6)), 9),
            "imag_f64": round(float(np.imag(p6)), 9),
            "radius_f64": round(float(abs(p6)), 9),
            "radius_f32": round(float(abs(p3)), 9),
            "margin_f32": round(float(1.0 - abs(p3)), 9),
            "bibo_stable": bool(abs(p3) < 1.0),
        })

    return {
        "stage": name,
        "sos_sections": int(sos_f64.shape[0]),
        "num_poles": int(len(p64)),
        "max_pole_radius_f64": round(max_r64, 9),
        "max_pole_radius_f32": round(max_r32, 9),
        "stability_margin_f64": round(margin_f64, 9),
        "stability_margin_f32": round(margin_f32, 9),
        "impulse_tail_100ms_peak_f32": tail_peak,
        "bibo_stable": bibo_stable,
        "poles": poles_rows,
        "_p64": p64,
        "_z64": z64,
    }


def main() -> None:
    z_cascade = np.vstack([DC_SOS, HP14_SOS])
    a_cascade = np.vstack([DC_SOS, HP14_SOS, A_WEIGHT_SOS])

    st_dc = analyze_sos_stage("DC_BLOCKER_EMA", DC_SOS)
    st_hp = analyze_sos_stage("HPF14_BUTTERWORTH_4TH", HP14_SOS)
    st_aw = analyze_sos_stage("IEC61672_A_WEIGHT_4SOS", A_WEIGHT_SOS)
    st_zt = analyze_sos_stage("CASCADE_Z_PATH_DC_HPF14", z_cascade)
    st_at = analyze_sos_stage("CASCADE_A_PATH_DC_HPF14_AW", a_cascade)

    # Evaluate frequency responses at datasheet & IEC reference frequencies
    check_freqs = np.array([0.001, 5.0, 14.0, 20.0, 31.5, 60.0, 63.0, 125.0, 250.0, 500.0,
                            1000.0, 2500.0, 5000.0, 8000.0, 10000.0, 15000.0, 20000.0], dtype=np.float64)
    _, h_dc = signal.sosfreqz(DC_SOS, worN=check_freqs, fs=FS)
    _, h_hp = signal.sosfreqz(HP14_SOS, worN=check_freqs, fs=FS)
    _, h_aw = signal.sosfreqz(A_WEIGHT_SOS, worN=check_freqs, fs=FS)
    _, h_zt = signal.sosfreqz(z_cascade, worN=check_freqs, fs=FS)
    _, h_at = signal.sosfreqz(a_cascade, worN=check_freqs, fs=FS)
    iec_ref = iec_a_weight_db(check_freqs)

    def to_db(h: np.ndarray) -> np.ndarray:
        return 20.0 * np.log10(np.maximum(np.abs(h), 1e-12))

    freq_table: List[dict] = []
    for i, f in enumerate(check_freqs):
        freq_table.append({
            "freq_hz": float(f),
            "dc_blocker_db": round(float(to_db(h_dc)[i]), 4),
            "hpf14_db": round(float(to_db(h_hp)[i]), 4),
            "z_path_total_db": round(float(to_db(h_zt)[i]), 4),
            "a_weight_only_db": round(float(to_db(h_aw)[i]), 4),
            "a_path_total_db": round(float(to_db(h_at)[i]), 4),
            "iec_61672_analytical_db": round(float(iec_ref[i]), 4),
            "a_only_err_db": round(float(to_db(h_aw)[i] - iec_ref[i]), 4),
            "a_cascade_err_db": round(float(to_db(h_at)[i] - iec_ref[i]), 4),
        })

    # Key datasheet compliance metrics (INMP441 flat band 60 Hz - 15 kHz)
    inmp_band = np.geomspace(60.0, 15000.0, 1000)
    _, h_z_inmp = signal.sosfreqz(z_cascade, worN=inmp_band, fs=FS)
    z_inmp_db = to_db(h_z_inmp)
    z_inmp_max_dev = float(np.max(np.abs(z_inmp_db)))

    _, h_a_inmp = signal.sosfreqz(a_cascade, worN=inmp_band, fs=FS)
    a_inmp_err = float(np.max(np.abs(to_db(h_a_inmp) - iec_a_weight_db(inmp_band))))

    # Save CSV poles table
    ev_dir = Path(__file__).resolve().parents[1] / "evidence"
    ev_dir.mkdir(parents=True, exist_ok=True)
    all_poles = st_dc["poles"] + st_hp["poles"] + st_aw["poles"]
    with (ev_dir / "filter_stability_poles.csv").open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=["stage", "pole_idx", "real_f64", "imag_f64", "radius_f64", "radius_f32", "margin_f32", "bibo_stable"])
        w.writeheader()
        w.writerows(all_poles)

    # Save JSON summary report
    clean = lambda s: {k: v for k, v in s.items() if not k.startswith("_")}
    report = {
        "fs_hz": FS,
        "datasheet_reference": {
            "microphone": "TDK INMP441",
            "flat_band_hz": [60.0, 15000.0],
            "sensitivity_dbfs_at_94db_spl": -26.0,
            "standard_weighting": "IEC 61672-1 A-weighting (4-SOS bilinear) and Z-weighting (flat 20 Hz - 20 kHz)",
        },
        "engineering_conclusion_dc_hpf14": {
            "keep_dc_blocker_and_hpf14": True,
            "reason": (
                "WAJIB DIPERTAHANKAN: Jalur Z (LZeq) dan FFT tidak melewati filter A; tanpa DC Blocker + HPF14, "
                "DC offset MEMS INMP441 (-3%..-8% FS) langsung mengunci LZeq di ~85-105 dBZ palsu dan merusak FFT. "
                "Di pita datasheet INMP441 (60 Hz - 15 kHz), deviasi jalur Z hanya "
                f"{z_inmp_max_dev:.5f} dB dan galat maksimum jalur A penuh hanya {a_inmp_err:.4f} dB."
            ),
            "z_path_max_deviation_60hz_15khz_db": round(z_inmp_max_dev, 6),
            "a_cascade_max_err_60hz_15khz_db": round(a_inmp_err, 5),
        },
        "all_stages_bibo_stable_f64_and_f32": all(s["bibo_stable"] for s in [st_dc, st_hp, st_aw, st_zt, st_at]),
        "stages": [clean(st_dc), clean(st_hp), clean(st_aw), clean(st_zt), clean(st_at)],
        "frequency_response_table": freq_table,
    }
    (ev_dir / "filter_stability_report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")

    # Generate high-clarity Pole-Zero + Bode Magnitude Plot (evidence/filter_stability_bode_pz.png)
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(14, 5.8), dpi=150)
    fig.patch.set_facecolor("#FFFFFF")

    # Subplot 1: Unit Circle Pole-Zero Map
    theta = np.linspace(0, 2 * np.pi, 400)
    ax1.plot(np.cos(theta), np.sin(theta), "k-", linewidth=1.4, label="Unit Circle |z| = 1")
    ax1.axhline(0, color="#94A3B8", linewidth=0.8)
    ax1.axvline(0, color="#94A3B8", linewidth=0.8)
    ax1.scatter(np.real(st_dc["_p64"]), np.imag(st_dc["_p64"]), marker="x", s=85, c="#7C3AED", linewidths=2.2, label="Pole DC Blocker (|p|=0.9995)")
    ax1.scatter(np.real(st_hp["_p64"]), np.imag(st_hp["_p64"]), marker="x", s=85, c="#EA580C", linewidths=2.2, label=f"Pole HPF14 (max|p|={st_hp['max_pole_radius_f32']:.5f})")
    ax1.scatter(np.real(st_aw["_p64"]), np.imag(st_aw["_p64"]), marker="x", s=85, c="#1D4ED8", linewidths=2.2, label=f"Pole IEC A-Weight (max|p|={st_aw['max_pole_radius_f32']:.5f})")
    ax1.scatter(np.real(st_at["_z64"]), np.imag(st_at["_z64"]), marker="o", s=50, facecolors="none", edgecolors="#15803D", linewidths=1.4, label="Zeros (Semua Tahap)")
    ax1.set_xlim(-1.2, 1.2)
    ax1.set_ylim(-1.2, 1.2)
    ax1.set_aspect("equal")
    ax1.set_title("Peta Pole-Zero (Semua Pole |z| < 1 -> BIBO STABIL)", fontweight="bold")
    ax1.set_xlabel("Real(z)")
    ax1.set_ylabel("Imag(z)")
    ax1.grid(True, linestyle="-", alpha=0.25)
    ax1.legend(loc="lower left", fontsize=8.5, frameon=True)

    # Subplot 2: Bode Magnitude Response (1 Hz - 20 kHz) with INMP441 passband shading
    f_grid = np.geomspace(1.0, 20000.0, 1200)
    _, hz_g = signal.sosfreqz(z_cascade, worN=f_grid, fs=FS)
    _, ha_g = signal.sosfreqz(a_cascade, worN=f_grid, fs=FS)
    ax2.axvspan(60.0, 15000.0, color="#FFE6CC", alpha=0.55, label="Pita Datar Datasheet INMP441 (60 Hz - 15 kHz)")
    ax2.semilogx(f_grid, to_db(hz_g), color="#B45309", linewidth=2.2, label="Jalur Z Total: DC Blocker + HPF14")
    ax2.semilogx(f_grid, to_db(ha_g), color="#1D4ED8", linewidth=2.2, label="Jalur A Total: DC + HPF14 + IEC 61672-1 A")
    ax2.semilogx(f_grid, iec_a_weight_db(f_grid), color="#000000", linewidth=1.2, linestyle="--", label="Kurva Analitik IEC 61672-1 A")
    ax2.axvline(14.0, color="#DC2626", linewidth=1.0, linestyle=":", label="Cutoff HPF14 (14 Hz)")
    ax2.set_xlim(1.0, 20000.0)
    ax2.set_ylim(-80.0, 8.0)
    ax2.set_title("Respons Frekuensi Filter Digital SONOMETRI (Fs = 48 kHz)", fontweight="bold")
    ax2.set_xlabel("Frekuensi (Hz)")
    ax2.set_ylabel("Penguatan (dB)")
    ax2.grid(True, which="both", linestyle="-", alpha=0.25)
    ax2.legend(loc="lower right", fontsize=8.2, frameon=True)

    plt.tight_layout()
    plt.savefig(ev_dir / "filter_stability_bode_pz.png", dpi=150)
    plt.close(fig)

    print("=== SONOMETRI Transfer Function & BIBO Stability Verification ===")
    for s in [st_dc, st_hp, st_aw, st_zt, st_at]:
        print(f"  {s['stage']:<28} | poles={s['num_poles']} | max|p|_f64={s['max_pole_radius_f64']:.7f} | max|p|_f32={s['max_pole_radius_f32']:.7f} | margin_f32={s['stability_margin_f32']:.7f} | STABLE={s['bibo_stable']}")
    print(f"  INMP441 Datasheet Band (60 Hz - 15 kHz): Z-path max dev = {z_inmp_max_dev:.5f} dB | A-cascade max err vs IEC = {a_inmp_err:.4f} dB")
    if not report["all_stages_bibo_stable_f64_and_f32"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
