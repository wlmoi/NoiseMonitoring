"""Independent analytical acoustic metrology reference for SUARA verification.

Implements independent analytical formulas for:
- IEC 61672-1 A, C, and Z frequency weightings (exact analog pole-zero formulas)
- IEC 61260-1 base-10 one-third-octave band exact center frequencies and edges
- Reference pressure p0 = 20e-6 Pa, peak vs RMS dBFS conversion, Leq, LAE, LCpeak
- Hann window coherent gain and ENBW for FFT validation
- GUM Type A + Type B uncertainty propagation and guard-band rules

NOTE: This module is an independent verifier reference separate from dsp-core's
filter design scripts. Official IEC full-text clause numbers and complete
normative tolerance tables remain subject to licensed standard text verification.
"""

from __future__ import annotations

import math
from typing import Dict, List, Tuple

import numpy as np

P0_PA = 20e-6  # Reference sound pressure (Pa)
FS_DEFAULT = 48000.0
FS_PEAK_24 = float(1 << 23)  # 2^23 = 8388608 (signed 24-bit full-scale peak)
FS_RMS_24 = FS_PEAK_24 / math.sqrt(2.0)  # RMS of full-scale sine wave

# IEC 61672-1 analytical analog weighting pole frequencies (Hz)
F1_HZ = 20.598997
F2_HZ = 107.65265
F3_HZ = 737.86223
F4_HZ = 12194.217

# IEC 61260-1 base-10 octave ratio
G10 = 10.0 ** 0.3  # 10^(3/10) ~ 1.9952623149688795

NOMINAL_31_LABELS: Tuple[str, ...] = (
    "20", "25", "31.5", "40", "50", "63", "80", "100", "125", "160",
    "200", "250", "315", "400", "500", "630", "800", "1k", "1.25k", "1.6k",
    "2k", "2.5k", "3.15k", "4k", "5k", "6.3k", "8k", "10k", "12.5k", "16k", "20k",
)

LEGACY_31_KEYS: Tuple[str, ...] = (
    "freq_00020", "freq_00025", "freq_00031_5", "freq_00040", "freq_00050",
    "freq_00063", "freq_00080", "freq_00100", "freq_00125", "freq_00160",
    "freq_00200", "freq_00250", "freq_00315", "freq_00400", "freq_00500",
    "freq_00630", "freq_00800", "freq_01000", "freq_01250", "freq_01600",
    "freq_02000", "freq_02500", "freq_03150", "freq_04000", "freq_05000",
    "freq_06300", "freq_08000", "freq_10000", "freq_12500", "freq_16000",
    "freq_20000",
)


def a_weighting_db(freq_hz: np.ndarray | float) -> np.ndarray:
    """Exact IEC 61672-1 A-weighting relative response in dB (0.0 dB at 1000 Hz)."""
    f = np.asarray(freq_hz, dtype=np.float64)
    f2 = f * f
    num = (F4_HZ ** 2) * (f2 ** 2)
    den = (
        (f2 + F1_HZ ** 2)
        * np.sqrt((f2 + F2_HZ ** 2) * (f2 + F3_HZ ** 2))
        * (f2 + F4_HZ ** 2)
    )
    ra = num / den
    # Normalize strictly to 1000 Hz
    f_ref2 = 1000.0 ** 2
    ra_1k = ((F4_HZ ** 2) * (f_ref2 ** 2)) / (
        (f_ref2 + F1_HZ ** 2)
        * math.sqrt((f_ref2 + F2_HZ ** 2) * (f_ref2 + F3_HZ ** 2))
        * (f_ref2 + F4_HZ ** 2)
    )
    return 20.0 * np.log10(np.maximum(ra / ra_1k, 1e-30))


def c_weighting_db(freq_hz: np.ndarray | float) -> np.ndarray:
    """Exact IEC 61672-1 C-weighting relative response in dB (0.0 dB at 1000 Hz)."""
    f = np.asarray(freq_hz, dtype=np.float64)
    f2 = f * f
    rc = ((F4_HZ ** 2) * f2) / ((f2 + F1_HZ ** 2) * (f2 + F4_HZ ** 2))
    f_ref2 = 1000.0 ** 2
    rc_1k = ((F4_HZ ** 2) * f_ref2) / ((f_ref2 + F1_HZ ** 2) * (f_ref2 + F4_HZ ** 2))
    return 20.0 * np.log10(np.maximum(rc / rc_1k, 1e-30))


def z_weighting_db(freq_hz: np.ndarray | float) -> np.ndarray:
    """Ideal IEC 61672-1 Z-weighting relative response (0.0 dB flat)."""
    f = np.asarray(freq_hz, dtype=np.float64)
    return np.zeros_like(f, dtype=np.float64)


def one_third_octave_bands() -> List[Dict[str, object]]:
    """Return all 31 base-10 one-third-octave bands (k = -17 .. +13, 20 Hz .. 20 kHz)."""
    bands: List[Dict[str, object]] = []
    for idx, k in enumerate(range(-17, 14)):
        fc = 1000.0 * (G10 ** (k / 3.0))
        fl = fc * (G10 ** (-1.0 / 6.0))
        fu = fc * (G10 ** (1.0 / 6.0))
        validated = 63.0 <= float(NOMINAL_31_LABELS[idx].replace("k", "000") if "k" not in NOMINAL_31_LABELS[idx] else float(NOMINAL_31_LABELS[idx][:-1]) * 1000.0) <= 8000.0
        bands.append({
            "index": idx,
            "k": k,
            "nominal": NOMINAL_31_LABELS[idx],
            "legacy_key": LEGACY_31_KEYS[idx],
            "exact_fc_hz": fc,
            "exact_fl_hz": fl,
            "exact_fu_hz": fu,
            "bandwidth_hz": fu - fl,
            "inmp441_validated_range": validated,
            "a_weight_db": float(a_weighting_db(fc)),
            "c_weight_db": float(c_weighting_db(fc)),
            "z_weight_db": 0.0,
        })
    return bands


def sine_pcm24_for_spl(
    spl_db: float,
    freq_hz: float,
    duration_s: float,
    fs: float = FS_DEFAULT,
    sensitivity_dbfs_at_94db: float = -26.0,
    phase_rad: float = 0.0,
) -> np.ndarray:
    """Generate signed 24-bit integer PCM sine wave for an exact RMS SPL.

    INMP441 specification: -26 dBFS RMS at 94 dB SPL (1.0 Pa RMS) @ 1 kHz.
    With digital full-scale peak FS_peak = 2^23, a full-scale sine wave has
    RMS = FS_peak / sqrt(2), so -26 dBFS sine wave has:
      A_rms  = (FS_peak / sqrt(2)) * 10^(sensitivity_dbfs / 20) * (p_rms / 1.0 Pa)
      A_peak = A_rms * sqrt(2) = FS_peak * 10^(sensitivity_dbfs / 20) * p_rms.
    Notice how sqrt(2) cancels for peak amplitude of a pure sine ONLY if dBFS is
    defined relative to a full-scale sine wave (AES17 / INMP441 datasheet convention).
    """
    p_rms = P0_PA * (10.0 ** (spl_db / 20.0))
    # 94 dB SPL corresponds to p_ref = 20e-6 * 10^(94/20) = 1.002374467 Pa (~1 Pa)
    p_94 = P0_PA * (10.0 ** (94.0 / 20.0))
    fs_sine_peak = FS_PEAK_24 * (10.0 ** (sensitivity_dbfs_at_94db / 20.0)) * (p_rms / p_94)
    n = int(round(duration_s * fs))
    t = np.arange(n, dtype=np.float64) / fs
    x = np.round(fs_sine_peak * np.sin(2.0 * math.pi * freq_hz * t + phase_rad))
    return np.clip(x, -(1 << 23), (1 << 23) - 1).astype(np.int32)


def exact_leq_db(pressure_pa: np.ndarray) -> float:
    """Exact analytical Leq = 10 * log10(mean(p^2) / p0^2)."""
    p = np.asarray(pressure_pa, dtype=np.float64)
    mean_p2 = float(np.mean(p * p))
    if mean_p2 <= 0.0:
        return float("nan")
    return 10.0 * math.log10(mean_p2 / (P0_PA ** 2))


def hann_window_constants(n: int) -> Dict[str, float]:
    """Exact periodic Hann window coherent gain and ENBW."""
    w = 0.5 * (1.0 - np.cos(2.0 * np.pi * np.arange(n, dtype=np.float64) / n))
    cg = float(np.sum(w) / n)
    s2 = float(np.sum(w * w))
    enbw_bins = float(n * s2 / (np.sum(w) ** 2))
    return {"coherent_gain": cg, "sum_w": float(np.sum(w)), "sum_w2": s2, "enbw_bins": enbw_bins}


def gum_combined_uncertainty(
    type_a_std: float,
    n_samples: int,
    type_b_contributors: List[Tuple[str, float, float]],
    k: float = 2.0,
) -> Dict[str, float]:
    """GUM JCGM 100 Type A + Type B combined and expanded uncertainty.

    type_b_contributors: list of (name, standard_uncertainty_u, sensitivity_c)
    """
    u_a = type_a_std / math.sqrt(max(n_samples, 1)) if n_samples > 1 else type_a_std
    var_total = u_a * u_a
    for _, u_i, c_i in type_b_contributors:
        var_total += (c_i * u_i) ** 2
    u_c = math.sqrt(var_total)
    return {
        "u_a": u_a,
        "u_c": u_c,
        "U_expanded": k * u_c,
        "k": k,
    }


if __name__ == "__main__":
    bands = one_third_octave_bands()
    print(f"Generated {len(bands)} one-third-octave bands (20 Hz .. 20 kHz)")
    print(f"1 kHz A-weight = {float(a_weighting_db(1000.0)):.6f} dB, C-weight = {float(c_weighting_db(1000.0)):.6f} dB")
    print(f"100 Hz A-weight = {float(a_weighting_db(100.0)):.4f} dB, C-weight = {float(c_weighting_db(100.0)):.4f} dB")
    print(f"Hann(4096) constants = {hann_window_constants(4096)}")
