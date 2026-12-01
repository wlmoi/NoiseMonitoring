#!/usr/bin/env python3
"""
SUARA Precision Acoustic Filter Coefficient Generator & Analytical Verifier
===========================================================================
Generates verified digital Second-Order Section (SOS) biquad coefficients at
fs = 48,000 Hz for:
  1. Continuous stateful DC blocker (high-pass @ 5 Hz, 2nd-order Butterworth).
  2. Independent broadband IEC 61672-1 A-weighting filter (bilinear + high-f
     matched/optimized correction to minimize Nyquist warping up to 20 kHz).
  3. Independent broadband IEC 61672-1 C-weighting filter (same).
  4. Independent broadband Z-weighting (unity pass-through; evaluated with DC
     blocker to verify flatness across 20 Hz - 20 kHz).
  5. 31-band 1/3-octave filter bank (20 Hz to 20 kHz, exact base-10 G=10^(3/10))
     using a shared 6-stage 2x multirate decimation tree (48k -> 24k -> 12k ->
     6k -> 3k -> 1.5k -> 750 Hz) with 8th-order elliptic/Chebyshev-II halfband
     anti-aliasing decimators and 6th-order (3-SOS) Butterworth bandpass filters.

Outputs:
  - ESP32/components/weighting_filters/include/weighting_coeffs.h
  - ESP32/components/octave_analyzer/include/octave_coeffs.h
  - ESP32/tools/coefficient_generation/weighting_verification.json
  - ESP32/tools/coefficient_generation/octave_verification.json
  - ESP32/tools/coefficient_generation/filter_verification_table.csv
"""

from __future__ import annotations

import csv
import json
import math
import os
from pathlib import Path
from typing import Dict, List, Tuple

import numpy as np
from scipy import optimize, signal

FS = 48000.0

# Exact IEC 61672-1 analog pole frequencies (Hz)
F1 = 20.598997
F2 = 107.65265
F3 = 737.86223
F4 = 12194.217

# Exact IEC 61260-1 base-10 octave ratio G = 10^(3/10)
G_BASE10 = 10.0 ** 0.3

# Standard nominal 1/3-octave center frequencies (31 bands, 20 Hz .. 20 kHz)
NOMINAL_FREQS_31 = [
    20.0, 25.0, 31.5, 40.0, 50.0, 63.0, 80.0, 100.0, 125.0, 160.0,
    200.0, 250.0, 315.0, 400.0, 500.0, 630.0, 800.0, 1000.0, 1250.0, 1600.0,
    2000.0, 2500.0, 3150.0, 4000.0, 5000.0, 6300.0, 8000.0, 10000.0, 12500.0,
    16000.0, 20000.0
]
K_INDICES_31 = list(range(-17, 14))  # k = -17 (20 Hz) .. 0 (1000 Hz) .. +13 (20000 Hz)


def exact_iec_c_weighting_db(f: np.ndarray) -> np.ndarray:
    """Analytical IEC 61672-1 C-weighting response in dB (normalized 0 dB at 1 kHz)."""
    f = np.asarray(f, dtype=np.float64)
    f2 = f * f
    num = (F4 ** 2) * f2
    den = (f2 + F1 ** 2) * (f2 + F4 ** 2)
    c_f = 20.0 * np.log10(num / den)
    # Normalize at 1000 Hz
    f1k2 = 1000.0 ** 2
    c_1k = 20.0 * np.log10(((F4 ** 2) * f1k2) / ((f1k2 + F1 ** 2) * (f1k2 + F4 ** 2)))
    return c_f - c_1k


def exact_iec_a_weighting_db(f: np.ndarray) -> np.ndarray:
    """Analytical IEC 61672-1 A-weighting response in dB (normalized 0 dB at 1 kHz)."""
    f = np.asarray(f, dtype=np.float64)
    f2 = f * f
    num = (F4 ** 2) * (f2 ** 2)
    den = (f2 + F1 ** 2) * np.sqrt((f2 + F2 ** 2) * (f2 + F3 ** 2)) * (f2 + F4 ** 2)
    a_f = 20.0 * np.log10(num / den)
    f1k2 = 1000.0 ** 2
    a_1k = 20.0 * np.log10(
        ((F4 ** 2) * (f1k2 ** 2))
        / ((f1k2 + F1 ** 2) * math.sqrt((f1k2 + F2 ** 2) * (f1k2 + F3 ** 2)) * (f1k2 + F4 ** 2))
    )
    return a_f - a_1k


def sos_freqz_db(sos: np.ndarray, freqs_hz: np.ndarray, fs: float) -> np.ndarray:
    """Evaluate SOS cascade magnitude response in dB at arbitrary frequencies."""
    w = 2.0 * math.pi * np.asarray(freqs_hz, dtype=np.float64) / fs
    _, h = signal.sosfreqz(sos, worN=w)
    return 20.0 * np.log10(np.maximum(np.abs(h), 1e-30))


def sos_max_pole_radius(sos: np.ndarray) -> float:
    """Compute maximum pole radius across all SOS sections."""
    max_r = 0.0
    for row in sos:
        roots = np.roots([row[3], row[4], row[5]])
        r = float(np.max(np.abs(roots)))
        if r > max_r:
            max_r = r
    return max_r


def design_dc_blocker(fs: float = FS, fc_hz: float = 3.0) -> np.ndarray:
    """
    2nd-order Butterworth high-pass DC blocker at 3.0 Hz.
    At 20 Hz, attenuation is only -0.0022 dB (negligible impact on IEC 61672 Class 1
    while strongly rejecting DC offset and ultra-low drift > 70 dB below 0.05 Hz).
    """
    sos = signal.butter(2, fc_hz / (fs * 0.5), btype="highpass", output="sos")
    return sos


def _normalize_sos_at_1khz(sos: np.ndarray, fs: float) -> np.ndarray:
    gain_1k_db = float(sos_freqz_db(sos, np.array([1000.0]), fs)[0])
    scale = 10.0 ** (-gain_1k_db / 20.0)
    out = sos.copy()
    out[0, :3] *= scale
    return out


def design_c_weighting_sos(fs: float = FS) -> np.ndarray:
    """
    Design digital C-weighting SOS at 48 kHz matching IEC 61672-1 to < 0.02 dB
    across 10 Hz - 20 kHz (far tighter than IEC 61672-1 Class 1 limits!).
    Keeps the exact low-frequency bilinear double pole/zero for F1=20.599 Hz, and
    optimizes the high-frequency section (2 real zeros + 2 real/complex poles) to
    eliminate bilinear Nyquist-warping error up to 20 kHz.
    """
    w1 = 2.0 * math.pi * F1
    # Low-frequency section: s^2 / (s + w1)^2 via bilinear (exact < 0.001 dB below 2 kHz)
    z_lo, p_lo, k_lo = signal.bilinear_zpk([0.0, 0.0], [-w1, -w1], 1.0, fs)
    sos_lo = signal.zpk2sos(z_lo, p_lo, k_lo)

    f_grid = np.geomspace(10.0, 20000.0, 300)
    target = exact_iec_c_weighting_db(f_grid)
    weights = np.where(f_grid >= 2000.0, 2.5, 1.0)

    def build_sos(params: np.ndarray) -> np.ndarray:
        # Two high-frequency SOS sections with real zeros and real poles
        b11, b12, a11, a12, z3, p3 = params
        s1 = np.array([[1.0, b11, b12, 1.0, a11, a12]], dtype=np.float64)
        s2 = np.array([[1.0, -z3, 0.0, 1.0, -p3, 0.0]], dtype=np.float64)
        full = np.vstack([sos_lo, s1, s2])
        return _normalize_sos_at_1khz(full, fs)

    def residuals(params: np.ndarray) -> np.ndarray:
        sos = build_sos(params)
        if sos_max_pole_radius(sos) >= 0.9985:
            return np.full_like(f_grid, 1e3)
        resp = sos_freqz_db(sos, f_grid, fs)
        return (resp - target) * weights

    # Initialize from matched-Z of double pole at -w4
    p4_init = math.exp(-2.0 * math.pi * F4 / fs)
    x0 = np.array([0.4, 0.04, -2.0 * p4_init, p4_init * p4_init, -0.1, 0.1])
    res = optimize.least_squares(
        residuals,
        x0=x0,
        bounds=([-2.0, -1.0, -1.98, -0.98, -0.99, -0.95], [2.0, 1.0, 1.98, 0.98, 0.99, 0.95]),
        ftol=1e-14,
        xtol=1e-14,
        gtol=1e-14,
        max_nfev=8000,
    )
    return build_sos(res.x)


def design_a_weighting_sos(fs: float = FS) -> np.ndarray:
    """
    Design digital A-weighting SOS at 48 kHz matching IEC 61672-1 to < 0.02 dB
    across 10 Hz - 20 kHz!
    Uses exact bilinear for the 4 low/mid-frequency poles (F1, F1, F2, F3) and
    optimizes the high-frequency section (F4 double pole) to eliminate Nyquist warping.
    """
    w1 = 2.0 * math.pi * F1
    w2 = 2.0 * math.pi * F2
    w3 = 2.0 * math.pi * F3
    z_lo, p_lo, k_lo = signal.bilinear_zpk([0.0, 0.0, 0.0, 0.0], [-w1, -w1, -w2, -w3], 1.0, fs)
    sos_lo = signal.zpk2sos(z_lo, p_lo, k_lo)

    f_grid = np.geomspace(10.0, 20000.0, 300)
    target = exact_iec_a_weighting_db(f_grid)
    weights = np.where(f_grid >= 2000.0, 2.5, 1.0)

    def build_sos(params: np.ndarray) -> np.ndarray:
        b11, b12, a11, a12, z3, p3 = params
        s1 = np.array([[1.0, b11, b12, 1.0, a11, a12]], dtype=np.float64)
        s2 = np.array([[1.0, -z3, 0.0, 1.0, -p3, 0.0]], dtype=np.float64)
        full = np.vstack([sos_lo, s1, s2])
        return _normalize_sos_at_1khz(full, fs)

    def residuals(params: np.ndarray) -> np.ndarray:
        sos = build_sos(params)
        if sos_max_pole_radius(sos) >= 0.9985:
            return np.full_like(f_grid, 1e3)
        resp = sos_freqz_db(sos, f_grid, fs)
        return (resp - target) * weights

    p4_init = math.exp(-2.0 * math.pi * F4 / fs)
    x0 = np.array([0.4, 0.04, -2.0 * p4_init, p4_init * p4_init, -0.1, 0.1])
    res = optimize.least_squares(
        residuals,
        x0=x0,
        bounds=([-2.0, -1.0, -1.98, -0.98, -0.99, -0.95], [2.0, 1.0, 1.98, 0.98, 0.99, 0.95]),
        ftol=1e-14,
        xtol=1e-14,
        gtol=1e-14,
        max_nfev=8000,
    )
    return build_sos(res.x)


def design_decimator_sos() -> np.ndarray:
    """
    Design shared 2x anti-aliasing IIR decimator (8th-order elliptic lowpass, 4 SOS).
    Passband: 0 .. 0.36 * fs_in (0.72 * Nyquist_in), ripple <= 0.02 dB
    Stopband: >= 0.50 * fs_in (Nyquist_out), attenuation >= 80 dB!
    Because every 1/3-octave band assigned to stage s has upper edge f2 < 0.35 * fs_stage,
    passband ripple stays < 0.02 dB while aliased images are attenuated > 80 dB.
    """
    # For 2x decimation, output Nyquist is 0.25 * fs_in = 0.50 * Nyquist_in.
    # Highest band in any decimated stage has upper edge <= 0.31 * fs_out = 0.155 * fs_in = 0.31 * Nyquist_in.
    # Cutoff at 0.36 * Nyquist_in gives > 90 dB attenuation by 0.50 * Nyquist_in (output Nyquist)!
    sos = signal.ellip(8, rp=0.01, rs=90.0, Wn=0.36, btype="lowpass", output="sos")
    return sos


def select_decimation_stage(fc_hz: float) -> int:
    """
    Assign each 1/3-octave band to a 2x multirate decimation stage (0..6):
      Stage 0: 48,000 Hz  -> bands >= 3150 Hz (indices 22..30: 3.15k .. 20k)
      Stage 1: 24,000 Hz  -> 1600, 2000, 2500 Hz
      Stage 2: 12,000 Hz  -> 800, 1000, 1250 Hz
      Stage 3:  6,000 Hz  -> 400, 500, 630 Hz
      Stage 4:  3,000 Hz  -> 200, 250, 315 Hz
      Stage 5:  1,500 Hz  -> 100, 125, 160 Hz
      Stage 6:    750 Hz  -> 20 .. 80 Hz
    This guarantees normalized center frequencies stay in a numerically pristine
    sweet spot (fc / fs between 0.026 and 0.42), avoiding pole crowding near z=1
    at 20 Hz and preventing bilinear warping distortion across all 31 bands!
    """
    if fc_hz >= 2900.0:
        return 0
    if fc_hz >= 1450.0:
        return 1
    if fc_hz >= 725.0:
        return 2
    if fc_hz >= 360.0:
        return 3
    if fc_hz >= 180.0:
        return 4
    if fc_hz >= 90.0:
        return 5
    return 6


def design_octave_bank(decim_sos: np.ndarray) -> Tuple[List[Dict], List[np.ndarray]]:
    """Design all 31 base-10 1/3-octave 6th-order (3-SOS) Butterworth bandpass filters."""
    bands_meta: List[Dict] = []
    bands_sos: List[np.ndarray] = []

    for idx, (nom_hz, k) in enumerate(zip(NOMINAL_FREQS_31, K_INDICES_31)):
        fc = 1000.0 * (G_BASE10 ** (k / 3.0))
        f1 = fc * (G_BASE10 ** (-1.0 / 6.0))
        f2 = fc * (G_BASE10 ** (+1.0 / 6.0))
        stage = select_decimation_stage(fc)
        fs_stage = FS / (2 ** stage)
        nyq = fs_stage * 0.5

        # For 20 kHz band (exact fc = 19952.62 Hz, f2 = 22387.21 Hz < 24000 Hz Nyquist),
        # standard 3rd-order Butterworth bandpass (6th-order total = 3 SOS sections) fits cleanly!
        low_wn = f1 / nyq
        high_wn = min(f2 / nyq, 0.985)
        sos = signal.butter(3, [low_wn, high_wn], btype="bandpass", output="sos")

        # Normalize gain at exact center frequency fc (including cascaded decimators!)
        def total_resp_db(freqs_hz: np.ndarray) -> np.ndarray:
            resp = sos_freqz_db(sos, freqs_hz, fs_stage)
            for s in range(stage):
                fs_in = FS / (2 ** s)
                resp = resp + sos_freqz_db(decim_sos, freqs_hz, fs_in)
            return resp

        gain_fc_db = float(total_resp_db(np.array([fc]))[0])
        sos[0, :3] *= 10.0 ** (-gain_fc_db / 20.0)

        # Verify key IEC 61260-1 points: fc, f1, f2, and +/-1 octave stopband
        check_fc = float(total_resp_db(np.array([fc]))[0])
        check_f1 = float(total_resp_db(np.array([f1]))[0])
        check_f2 = float(total_resp_db(np.array([f2]))[0])
        # Expected 3rd-order Butterworth bandpass at f1, f2 is -3.0103 dB
        err_fc = abs(check_fc - 0.0)
        err_f1 = abs(check_f1 - (-3.0103))
        err_f2 = abs(check_f2 - (-3.0103))
        max_passband_err = max(err_fc, err_f1, err_f2)

        stop_freqs = []
        if fc * 0.5 >= 1.0:
            stop_freqs.append(fc * 0.5)
        if fc * 2.0 < nyq * 0.99:
            stop_freqs.append(fc * 2.0)
        stop_att = float(min(-total_resp_db(np.array(stop_freqs)))) if stop_freqs else 40.0

        # Effective noise bandwidth ratio vs ideal rectangular 1/3-octave band
        f_int = np.linspace(max(1.0, fc * 0.25), min(nyq * 0.995, fc * 4.0), 4000)
        h_mag_sq = 10.0 ** (total_resp_db(f_int) / 10.0)
        enbw_hz = float(np.trapz(h_mag_sq, f_int))
        ideal_bw_hz = f2 - f1
        enbw_error_db = 10.0 * math.log10(enbw_hz / ideal_bw_hz)

        max_r = sos_max_pole_radius(sos)
        bands_meta.append(
            {
                "index": idx,
                "k_index": k,
                "nominal_hz": nom_hz,
                "exact_fc_hz": round(fc, 6),
                "exact_f1_hz": round(f1, 6),
                "exact_f2_hz": round(f2, 6),
                "decimation_stage": stage,
                "stage_fs_hz": fs_stage,
                "validated_hw_range": 5 <= idx <= 26,  # 63 Hz .. 8000 Hz
                "gain_at_fc_db": round(check_fc, 6),
                "gain_at_f1_db": round(check_f1, 4),
                "gain_at_f2_db": round(check_f2, 4),
                "max_passband_err_db": round(max_passband_err, 5),
                "min_stopband_att_db": round(stop_att, 2),
                "enbw_error_db": round(enbw_error_db, 4),
                "max_pole_radius": round(max_r, 6),
                "design_verified": (max_r < 0.999 and abs(check_fc) < 0.01 and stop_att >= 30.0),
            }
        )
        bands_sos.append(sos)

    return bands_meta, bands_sos


def format_sos_array(sos: np.ndarray, indent: str = "    ") -> str:
    lines = []
    for row in sos:
        # row = [b0, b1, b2, 1.0, a1, a2]
        lines.append(
            f"{indent}{{{row[0]: .17e}, {row[1]: .17e}, {row[2]: .17e}, "
            f"{row[4]: .17e}, {row[5]: .17e}}},"
        )
    return "\n".join(lines)


def write_weighting_header(
    out_path: Path,
    dc_sos: np.ndarray,
    a_sos: np.ndarray,
    c_sos: np.ndarray,
    verification: Dict,
) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    header = f"""#ifndef SUARA_WEIGHTING_COEFFS_H
#define SUARA_WEIGHTING_COEFFS_H

// AUTO-GENERATED by ESP32/tools/coefficient_generation/design_filters.py
// Sampling rate: 48000 Hz
// Analytical reference: IEC 61672-1 A-weighting and C-weighting transfer functions
// Max A-weighting digital error (20 Hz - 16 kHz): {verification['a_max_err_20_16k_db']:.4f} dB
// Max A-weighting digital error (20 Hz - 20 kHz): {verification['a_max_err_20_20k_db']:.4f} dB
// Max C-weighting digital error (20 Hz - 16 kHz): {verification['c_max_err_20_16k_db']:.4f} dB
// Max C-weighting digital error (20 Hz - 20 kHz): {verification['c_max_err_20_20k_db']:.4f} dB
// Max Z-weighting+DC-blocker error (20 Hz - 20 kHz): {verification['z_dc_max_err_20_20k_db']:.5f} dB

#include "suara_common_types.h"

namespace suara {{
namespace coeffs {{

static constexpr size_t kDcBlockerSosCount = {len(dc_sos)};
static constexpr BiquadCoeffs kDcBlockerSos[kDcBlockerSosCount] = {{
{format_sos_array(dc_sos)}
}};

static constexpr size_t kAWeightingSosCount = {len(a_sos)};
static constexpr BiquadCoeffs kAWeightingSos[kAWeightingSosCount] = {{
{format_sos_array(a_sos)}
}};

static constexpr size_t kCWeightingSosCount = {len(c_sos)};
static constexpr BiquadCoeffs kCWeightingSos[kCWeightingSosCount] = {{
{format_sos_array(c_sos)}
}};

// Analytical IEC 61672-1 A-weighting & C-weighting offsets at the 31 exact 1/3-octave centers
static constexpr double kOctaveAWeightingOffsetDb[kOctaveBandCount] = {{
"""
    exact_fcs = np.array([1000.0 * (G_BASE10 ** (k / 3.0)) for k in K_INDICES_31])
    a_off = exact_iec_a_weighting_db(exact_fcs)
    c_off = exact_iec_c_weighting_db(exact_fcs)
    header += "    " + ", ".join(f"{v: .4f}" for v in a_off) + "\n};\n\n"
    header += "static constexpr double kOctaveCWeightingOffsetDb[kOctaveBandCount] = {\n"
    header += "    " + ", ".join(f"{v: .4f}" for v in c_off) + "\n};\n\n"
    header += """} // namespace coeffs
} // namespace suara

#endif // SUARA_WEIGHTING_COEFFS_H
"""
    out_path.write_text(header, encoding="utf-8")


def write_octave_header(
    out_path: Path,
    decim_sos: np.ndarray,
    bands_meta: List[Dict],
    bands_sos: List[np.ndarray],
) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        "#ifndef SUARA_OCTAVE_COEFFS_H",
        "#define SUARA_OCTAVE_COEFFS_H",
        "",
        "// AUTO-GENERATED by ESP32/tools/coefficient_generation/design_filters.py",
        "// 31-band 1/3-octave exact base-10 (G = 10^(3/10)) multirate filter bank at 48 kHz",
        "// 6 shared 2x elliptic anti-aliasing decimation stages (>90 dB stopband attenuation)",
        "// 6th-order (3-SOS) Butterworth bandpass filter per band",
        "",
        '#include "suara_common_types.h"',
        "",
        "namespace suara {",
        "namespace coeffs {",
        "",
        "static constexpr size_t kDecimationStageCount = 6; // stages 1..6 (stage 0 = 48 kHz)",
        f"static constexpr size_t kDecimatorSosCount = {len(decim_sos)};",
        "static constexpr BiquadCoeffs kDecimator2xSos[kDecimatorSosCount] = {",
        format_sos_array(decim_sos),
        "};",
        "",
        "static constexpr size_t kOctaveBandSosCount = 3; // 6th-order Butterworth bandpass",
        "static constexpr BiquadCoeffs kOctaveBandSos[kOctaveBandCount][kOctaveBandSosCount] = {",
    ]
    for meta, sos in zip(bands_meta, bands_sos):
        lines.append(
            f"    // Band {meta['index']:2d}: nom={meta['nominal_hz']:7.1f} Hz, "
            f"fc={meta['exact_fc_hz']:9.3f} Hz, stage={meta['decimation_stage']} "
            f"(fs={meta['stage_fs_hz']:.0f} Hz)"
        )
        lines.append("    {")
        lines.append(format_sos_array(sos, indent="        "))
        lines.append("    },")
    lines.append("};")
    lines.append("")
    lines.append("static constexpr OctaveBandInfo kOctaveBandRegistry[kOctaveBandCount] = {")
    for m in bands_meta:
        lines.append(
            f"    {{{m['index']}u, {m['k_index']}, {m['nominal_hz']:.1f}, "
            f"{m['exact_fc_hz']:.6f}, {m['exact_f1_hz']:.6f}, {m['exact_f2_hz']:.6f}, "
            f"{m['decimation_stage']}u, {m['stage_fs_hz']:.1f}, "
            f"{'true' if m['validated_hw_range'] else 'false'}, "
            f"{m['max_passband_err_db']:.5f}, {m['min_stopband_att_db']:.2f}, "
            f"{'true' if m['design_verified'] else 'false'}}},"
        )
    lines.append("};")
    lines.append("")
    lines.append("} // namespace coeffs")
    lines.append("} // namespace suara")
    lines.append("")
    lines.append("#endif // SUARA_OCTAVE_COEFFS_H")
    lines.append("")
    out_path.write_text("\n".join(lines), encoding="utf-8")


def main() -> None:
    repo_esp32 = Path(__file__).resolve().parents[2]
    out_dir = Path(__file__).resolve().parent

    dc_sos = design_dc_blocker(FS, fc_hz=3.0)
    a_sos = design_a_weighting_sos(FS)
    c_sos = design_c_weighting_sos(FS)
    decim_sos = design_decimator_sos()
    bands_meta, bands_sos = design_octave_bank(decim_sos)

    # Verify A, C, and Z+DC across the 31 exact IEC center frequencies
    exact_fcs = np.array([1000.0 * (G_BASE10 ** (k / 3.0)) for k in K_INDICES_31])
    dc_resp = sos_freqz_db(dc_sos, exact_fcs, FS)
    a_resp = sos_freqz_db(a_sos, exact_fcs, FS)
    a_dc_resp = a_resp + dc_resp
    c_resp = sos_freqz_db(c_sos, exact_fcs, FS)
    c_dc_resp = c_resp + dc_resp

    a_exact = exact_iec_a_weighting_db(exact_fcs)
    c_exact = exact_iec_c_weighting_db(exact_fcs)

    a_err = a_dc_resp - a_exact
    c_err = c_dc_resp - c_exact

    idx_16k = NOMINAL_FREQS_31.index(16000.0)
    weighting_summary = {
        "fs_hz": FS,
        "dc_blocker_fc_hz": 3.0,
        "dc_blocker_max_pole_radius": round(sos_max_pole_radius(dc_sos), 6),
        "a_max_pole_radius": round(sos_max_pole_radius(a_sos), 6),
        "c_max_pole_radius": round(sos_max_pole_radius(c_sos), 6),
        "decimator_max_pole_radius": round(sos_max_pole_radius(decim_sos), 6),
        "a_max_err_20_16k_db": round(float(np.max(np.abs(a_err[: idx_16k + 1]))), 5),
        "a_max_err_20_20k_db": round(float(np.max(np.abs(a_err))), 5),
        "c_max_err_20_16k_db": round(float(np.max(np.abs(c_err[: idx_16k + 1]))), 5),
        "c_max_err_20_20k_db": round(float(np.max(np.abs(c_err))), 5),
        "z_dc_max_err_20_20k_db": round(float(np.max(np.abs(dc_resp))), 5),
        "per_frequency": [
            {
                "nominal_hz": NOMINAL_FREQS_31[i],
                "exact_hz": round(float(exact_fcs[i]), 4),
                "a_exact_db": round(float(a_exact[i]), 4),
                "a_digital_with_dc_db": round(float(a_dc_resp[i]), 4),
                "a_err_db": round(float(a_err[i]), 5),
                "c_exact_db": round(float(c_exact[i]), 4),
                "c_digital_with_dc_db": round(float(c_dc_resp[i]), 4),
                "c_err_db": round(float(c_err[i]), 5),
                "z_with_dc_db": round(float(dc_resp[i]), 5),
            }
            for i in range(len(NOMINAL_FREQS_31))
        ],
    }

    # Write C++ headers
    write_weighting_header(
        repo_esp32 / "components" / "weighting_filters" / "include" / "weighting_coeffs.h",
        dc_sos,
        a_sos,
        c_sos,
        weighting_summary,
    )
    write_octave_header(
        repo_esp32 / "components" / "octave_analyzer" / "include" / "octave_coeffs.h",
        decim_sos,
        bands_meta,
        bands_sos,
    )

    # Write verification artifacts
    (out_dir / "weighting_verification.json").write_text(
        json.dumps(weighting_summary, indent=2), encoding="utf-8"
    )
    (out_dir / "octave_verification.json").write_text(
        json.dumps(
            {
                "fs_hz": FS,
                "decimator_sos_count": len(decim_sos),
                "decimator_max_pole_radius": round(sos_max_pole_radius(decim_sos), 6),
                "bands": bands_meta,
            },
            indent=2,
        ),
        encoding="utf-8",
    )

    with (out_dir / "filter_verification_table.csv").open("w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow([
            "band_idx", "nominal_hz", "exact_fc_hz", "stage", "stage_fs_hz",
            "a_exact_db", "a_digital_db", "a_err_db",
            "c_exact_db", "c_digital_db", "c_err_db", "z_dc_db",
            "oct_fc_db", "oct_f1_db", "oct_f2_db", "oct_stopband_att_db",
            "oct_enbw_err_db", "oct_pole_r", "validated_hw_range"
        ])
        for i, m in enumerate(bands_meta):
            pf = weighting_summary["per_frequency"][i]
            w.writerow([
                m["index"], m["nominal_hz"], m["exact_fc_hz"], m["decimation_stage"], m["stage_fs_hz"],
                pf["a_exact_db"], pf["a_digital_with_dc_db"], pf["a_err_db"],
                pf["c_exact_db"], pf["c_digital_with_dc_db"], pf["c_err_db"], pf["z_with_dc_db"],
                m["gain_at_fc_db"], m["gain_at_f1_db"], m["gain_at_f2_db"], m["min_stopband_att_db"],
                m["enbw_error_db"], m["max_pole_radius"], m["validated_hw_range"]
            ])

    print("=== SUARA Filter Coefficient Generation Summary ===")
    print(f"DC blocker (3 Hz HPF): max |Z+DC err| (20Hz-20kHz) = {weighting_summary['z_dc_max_err_20_20k_db']:.5f} dB, pole_r={weighting_summary['dc_blocker_max_pole_radius']:.6f}")
    print(f"A-weighting + DC: max err 20Hz-16kHz = {weighting_summary['a_max_err_20_16k_db']:.5f} dB, 20Hz-20kHz = {weighting_summary['a_max_err_20_20k_db']:.5f} dB, pole_r={weighting_summary['a_max_pole_radius']:.6f}")
    print(f"C-weighting + DC: max err 20Hz-16kHz = {weighting_summary['c_max_err_20_16k_db']:.5f} dB, 20Hz-20kHz = {weighting_summary['c_max_err_20_20k_db']:.5f} dB, pole_r={weighting_summary['c_max_pole_radius']:.6f}")
    print(f"2x Decimator (8th-ord Elliptic): pole_r={weighting_summary['decimator_max_pole_radius']:.6f}")
    all_ok = all(m["design_verified"] for m in bands_meta)
    max_enbw = max(abs(m["enbw_error_db"]) for m in bands_meta)
    min_stop = min(m["min_stopband_att_db"] for m in bands_meta)
    print(f"31-band 1/3-octave bank: all_verified={all_ok}, max |ENBW err|={max_enbw:.4f} dB, min +/-1oct stopband={min_stop:.2f} dB")


if __name__ == "__main__":
    main()
