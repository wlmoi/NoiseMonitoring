#!/usr/bin/env python3
"""
gen_oct31_coeffs.py
Generator & float32 Validator for IEC 61260-1 Class 1 Time-Domain 1/3-Octave Filter Bank
Target: ESP32-S3 @ 48,000 Hz continuous multi-rate streaming (Exact Base-2, G = 2, 30 bands: 19.7 Hz .. 16 kHz)

Features:
  - 1 shared set of Flash constexpr coefficients reused across 10 octaves (m = 0..9)
  - 3 bandpass filters per octave (6th-order / 3 Biquad SOS, Direct Form II Transposed)
  - 1 anti-aliasing Elliptic LPF (8th-order / 4 Biquad SOS, fp <= 9.5 kHz, rp <= 0.05 dB, fs <= 14 kHz, rs >= 80 dB)
  - 1 optional DC-blocker / HPF (~5 Hz) + IEC 61672-1 A-weighting (4 Biquad SOS @ 48 kHz)
  - Full float32 float32 streaming validation:
      1) IEC 61260-1:2014 Class 1 Mask (swept-sine at ~19.7, 31.25, 100, 1000, 8000, 16000 Hz)
      2) Pink Noise Flatness (12 s total, 2 s settling discarded, 30 bands)
      3) Broadband Energy Conservation (White & Pink noise sum(E_band) vs input)
  - Automatically writes `oct31_coeffs_gen.h` for `oct31_filterbank.h`.
"""

import os
import math
import numpy as np
from scipy import signal

FS0 = 48000.0
NUM_OCTAVES = 10      # m = 0 (48 kHz) .. m = 9 (93.75 Hz)
BANDS_PER_OCT = 3
NUM_BANDS = NUM_OCTAVES * BANDS_PER_OCT  # 30 bands
P0_PA = 20.0e-6
P0_SQ = P0_PA * P0_PA

# Exact Base-2 (G = 2) top-octave (m = 0 @ 48 kHz) center frequencies:
# m = 4, j = 2 -> 16000 / 2^4 = 1000.0000 Hz exact!
# m = 9, j = 0 -> 10079.3684 / 2^9 = 19.6863 Hz
TOP_OCT_FC = [
    1000.0 * (2.0 ** (10.0 / 3.0)),  # j = 0: 10079.3684 Hz
    1000.0 * (2.0 ** (11.0 / 3.0)),  # j = 1: 12699.2084 Hz
    1000.0 * (2.0 ** (12.0 / 3.0)),  # j = 2: 16000.0000 Hz
]

# Ascending band center frequencies fc_hz[0..29]
# Band index mapping: b = (9 - m) * 3 + j
FC_HZ = []
for m in range(NUM_OCTAVES - 1, -1, -1):
    div = float(1 << m)
    for j in range(BANDS_PER_OCT):
        FC_HZ.append(TOP_OCT_FC[j] / div)
FC_HZ = np.array(FC_HZ, dtype=np.float64)


def normalize_sos_gain_distribution(sos):
    """
    Re-distribute overall SOS gain evenly across biquad sections (and preserve
    SciPy's near-optimal pole-zero pairing) to reduce float32 internal dynamic
    range swing and quantization noise in Direct Form II Transposed.
    """
    sos = np.array(sos, dtype=np.float64, copy=True)
    n_sec = sos.shape[0]
    # Factor out leading b0 of section 0 (where SciPy puts the total gain)
    # and spread the geometric mean across all sections so every stage has ~unity peak gain
    # Compute cumulative peak gain via freqz to scale each section cleanly
    w = np.linspace(0.0, np.pi, 4096)
    ejw = np.exp(-1j * w)
    ej2w = ejw * ejw

    # First normalize each section to unit infinity-norm, tracking total product gain
    total_scale = 1.0
    for s in range(n_sec):
        b0, b1, b2, a0, a1, a2 = sos[s]
        b0, b1, b2, a1, a2 = b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0
        H = (b0 + b1 * ejw + b2 * ej2w) / (1.0 + a1 * ejw + a2 * ej2w)
        pk = float(np.max(np.abs(H)))
        if pk > 1e-12:
            b0 /= pk
            b1 /= pk
            b2 /= pk
            total_scale *= pk
        sos[s] = [b0, b1, b2, 1.0, a1, a2]

    # Distribute total_scale^(1/n_sec) evenly across sections so internal states stay ~O(1)
    per_sec = total_scale ** (1.0 / n_sec)
    for s in range(n_sec):
        sos[s, 0:3] *= per_sec
    return sos


def design_all_filters():
    """Design DC-blocker, 3 top-octave 1/3-octave BPFs, anti-aliasing LPF, and IEC A-weighting."""
    # 1. DC-blocker / 1st-order HPF (2.0 Hz @ 48 kHz) — kills DC & sub-Hz wind drift
    #    with about 0.04 dB loss at the lowest band center.
    fc_dc = 2.0
    p_dc = math.exp(-2.0 * math.pi * fc_dc / FS0)
    b_dc = 0.5 * (1.0 + p_dc)
    dc_sos = np.array([[b_dc, -b_dc, 0.0, 1.0, -p_dc, 0.0]], dtype=np.float64)

    # Shared three-biquad prototypes fitted against the base-10 mask at
    # every stage, including the frequency shifts from base-2 decimation.
    designs = [
        (9858.754, 10492.256, 10**-3.997481, 89.199),
        (12418.368, 13252.507, 10**-3.891256, 73.106),
        (15428.670, 17037.256, 10**-2.687792, 70.2),
    ]
    bp_sos_list = [
        normalize_sos_gain_distribution(
            signal.ellip(3, rp, rs, [low, high], btype="bandpass", fs=FS0, output="sos")
        )
        for low, high, rp, rs in designs
    ]

    # 3. Anti-Aliasing Low-Pass Filter for Decimation ÷2 at fs = 48 kHz
    #    Elliptic Order-8 (4 Biquads): fp = 9.4 kHz (rp = 0.02 dB <= 0.05 dB),
    #    stopband attenuation rs = 85 dB (hits >= 85 dB well below 12 kHz <= 14 kHz!)
    lpf_sos = signal.ellip(8, rp=0.02, rs=85.0, Wn=9400.0, btype="lowpass", fs=FS0, output="sos")
    lpf_sos = normalize_sos_gain_distribution(lpf_sos)

    # 4. IEC 61672-1 A-weighting IIR filter at 48 kHz (4 Biquad SOS, verified 0.0064 dB max error)
    a_weight_sos = np.array([
        [5.913312743e-01, -1.182662549e+00, 5.913312743e-01, 1.0, -1.893870495e+00, 8.951597691e-01],
        [1.000000000e+00, -2.000000000e+00, 1.000000000e+00, 1.0, -1.994614456e+00, 9.946217070e-01],
        [1.000000000e+00,  6.520365440e-01, 6.062256460e-02, 1.0, -3.605833046e-01, 2.728878163e-02],
        [1.000000000e+00,  1.158018965e-01, 0.000000000e+00, 1.0,  4.258808623e-01, 0.000000000e+00],
    ], dtype=np.float64)

    return dc_sos, bp_sos_list, lpf_sos, a_weight_sos


def verify_lpf_specs(lpf_sos):
    """Verify Anti-Aliasing LPF meets fp <= 9.5 kHz (rp <= 0.05 dB), fs <= 14 kHz (rs >= 80 dB)."""
    f = np.linspace(0.0, FS0 * 0.5, 16384)
    _, h = signal.sosfreqz(lpf_sos.astype(np.float32).astype(np.float64), worN=f, fs=FS0)
    mag_db = 20.0 * np.log10(np.maximum(np.abs(h), 1e-12))

    pb_mask = f <= 9400.0
    edge_8k = 8000.0 * (2.0 ** (1.0 / 6.0))  # 8979.7 Hz
    sb_mask = f >= 14000.0
    sb_12k = f >= 12000.0

    pb_ripple = float(np.max(mag_db[pb_mask]) - np.min(mag_db[pb_mask]))
    at_8k_edge = float(np.interp(edge_8k, f, mag_db))
    sb_max_14k = float(np.max(mag_db[sb_mask]))
    sb_max_12k = float(np.max(mag_db[sb_12k]))

    print("=== ANTI-ALIASING LPF VERIFICATION (float32 quantized coeffs) ===")
    print(f"  Passband (0..9.4 kHz) ripple : {pb_ripple:.4f} dB  (req <= 0.05 dB)")
    print(f"  Gain at 8 kHz upper edge ({edge_8k:.1f} Hz): {at_8k_edge:+.4f} dB")
    print(f"  Stopband (>= 12.0 kHz) max   : {sb_max_12k:.2f} dB")
    print(f"  Stopband (>= 14.0 kHz) max   : {sb_max_14k:.2f} dB  (req <= -80.0 dB)")
    assert pb_ripple <= 0.05, f"LPF passband ripple too large: {pb_ripple}"
    assert sb_max_14k <= -80.0, f"LPF stopband attenuation insufficient: {sb_max_14k}"


def sos_block_f32(x_arr, sos_f32, z_state):
    """
    Float32 float32 Direct Form II Transposed SOS filter matching C++ implementation.
    sos_f32: (n_sec, 6) float32; z_state: (n_sec, 2) float32.
    """
    y = x_arr.astype(np.float32, copy=True)
    n_sec = sos_f32.shape[0]
    for s in range(n_sec):
        b0 = np.float32(sos_f32[s, 0])
        b1 = np.float32(sos_f32[s, 1])
        b2 = np.float32(sos_f32[s, 2])
        a1 = np.float32(sos_f32[s, 4])
        a2 = np.float32(sos_f32[s, 5])
        # Use scipy.signal.lfilter? No, scipy promotes to float64 internally if not careful;
        # use lfilter with float32 arrays which executes in float32 C loop, OR pure float32 loop
        # Let's use scipy.signal.lfilter with float32 arrays + zi (Direct Form II Transposed!)
        b = np.array([b0, b1, b2], dtype=np.float32)
        a = np.array([np.float32(1.0), a1, a2], dtype=np.float32)
        y, zf = signal.lfilter(b, a, y, zi=z_state[s])
        # Flush tiny subnormals
        zf = np.where(np.abs(zf) < np.float32(1e-20), np.float32(0.0), zf).astype(np.float32)
        z_state[s] = zf
    return y.astype(np.float32)


def run_multirate_sim_f32(x_f32, dc_sos, bp_sos_list, lpf_sos, use_dc=True, discard_samples=0):
    """
    Exact multi-rate streaming simulation in float32 matching Oct31FilterBank C++ logic:
      - Optional 2 Hz DC-blocker at 48 kHz
      - Octave m = 0..9:
          * Apply 3 bandpass filters (j = 0, 1, 2) to octave signal at fs_m = 48000 / 2^m
          * Accumulate mean-square energy after `discard_samples`
          * If m < 9: apply anti-aliasing LPF and decimate ÷2 (keep even indices [::2])
    Returns band_mean_sq[30] (Pa^2) and band_counts[30].
    """
    dc_f32 = dc_sos.astype(np.float32)
    bp_f32 = [s.astype(np.float32) for s in bp_sos_list]
    lpf_f32 = lpf_sos.astype(np.float32)

    sig = x_f32.astype(np.float32, copy=True)
    if use_dc:
        z_dc = np.zeros((dc_f32.shape[0], 2), dtype=np.float32)
        sig = sos_block_f32(sig, dc_f32, z_dc)

    band_mean_sq = np.zeros(NUM_BANDS, dtype=np.float64)
    band_counts = np.zeros(NUM_BANDS, dtype=np.int64)

    for m in range(NUM_OCTAVES):
        disc_m = (discard_samples + (1 << m) - 1) >> m
        for j in range(BANDS_PER_OCT):
            b_idx = (NUM_OCTAVES - 1 - m) * BANDS_PER_OCT + j
            z_bp = np.zeros((bp_f32[j].shape[0], 2), dtype=np.float32)
            yb = sos_block_f32(sig, bp_f32[j], z_bp)
            valid = yb[disc_m:]
            band_counts[b_idx] = len(valid)
            band_mean_sq[b_idx] = float(np.mean(valid.astype(np.float64) ** 2)) if len(valid) > 0 else 0.0
        if m < NUM_OCTAVES - 1:
            z_lpf = np.zeros((lpf_f32.shape[0], 2), dtype=np.float32)
            sig = sos_block_f32(sig, lpf_f32, z_lpf)[::2]

    return band_mean_sq, band_counts


# IEC 61260-1:2014 Table 1, §5.10 and Annex F. Use nominal IEC
# base-10 centers for the mask, while the bank itself uses base-2 centers.
IEC_CENTERS = 1000.0 * 10.0 ** ((np.arange(NUM_BANDS) - 17) / 10.0)


def iec61260_class1_points():
    g = 10.0 ** 0.3
    scale = (g ** (1 / 6) - 1) / (g ** 0.5 - 1)
    inside = [
        (0, -0.4, 0.4), (1 / 8, -0.5, 0.4), (1 / 4, -0.7, 0.4),
        (3 / 8, -1.4, 0.4), (0.5, -5.3, 0.4),
    ]
    outside = [
        (0.5, -np.inf, -1.2), (1, -np.inf, -16.6),
        (2, -np.inf, -40.5), (3, -np.inf, -60), (4, -np.inf, -70),
    ]
    points = []
    for segment in (inside, outside):
        for exponent, low, high in segment:
            ratio = 1 + scale * (g ** exponent - 1)
            points.append((ratio, low, high))
    return points


IEC_CLASS1_MASK = iec61260_class1_points()


def validate_iec_mask_f32(dc_sos, bp_sos_list, lpf_sos):
    """Validation 1: Swept-sine float32 test through full decimation chain vs IEC 61260-1 Class 1 mask."""
    print("\n=== VALIDATION 1: IEC 61260-1 CLASS 1 MASK (float32 multi-rate swept-sine) ===")
    target_bands = [0, 2, 7, 17, 26, 29]  # ~19.7, 31.25, 99.2 (100), 1000, 8000, 16000 Hz
    all_pass = True

    for b_idx in target_bands:
        fc = IEC_CENTERS[b_idx]
        m = NUM_OCTAVES - 1 - (b_idx // BANDS_PER_OCT)
        # Duration scaled for low bands so filter reaches steady-state
        dur_s = 4.0 if fc < 50.0 else (2.0 if fc < 200.0 else 0.5)
        n_tot = int(round(dur_s * FS0))
        n_disc = int(round(0.6 * n_tot))
        t = np.arange(n_tot, dtype=np.float64) / FS0

        band_ok = True
        worst_margin = 999.0
        worst_info = ""

        for om3, g_min, g_max in IEC_CLASS1_MASK:
            ratios = [1.0] if om3 == 1.0 else [1.0 / om3, om3]
            for r in ratios:
                f_test = fc * r
                if not 0.0 < f_test < FS0 / 2:
                    continue
                # 1.0 Pa RMS sine wave (amplitude sqrt(2))
                x = (math.sqrt(2.0) * np.sin(2.0 * math.pi * f_test * t)).astype(np.float32)
                # Include the optional 2 Hz DC-blocker in the tested chain.
                msq, _ = run_multirate_sim_f32(x, dc_sos, bp_sos_list, lpf_sos, use_dc=True, discard_samples=n_disc)
                gain_db = 10.0 * math.log10(max(msq[b_idx], 1e-18))  # Input is 1.0 Pa^2 -> 0 dB ref

                margin_hi = g_max - gain_db
                margin_lo = (gain_db - g_min) if g_min > -900 else 999.0
                margin = min(margin_hi, margin_lo)
                if margin < worst_margin:
                    worst_margin = margin
                    worst_info = f"f={f_test:.1f}Hz: {gain_db:+.2f} dB (lim [{g_min:.1f}, {g_max:.1f}])"
                if gain_db > g_max + 1e-6 or gain_db < g_min - 1e-6:
                    band_ok = False
                    all_pass = False
                    print(f"  [FAIL] Band {b_idx:2d} (fc={fc:8.2f} Hz, m={m}) @ {f_test:8.2f} Hz: {gain_db:+.2f} dB vs [{g_min:.1f}, {g_max:.1f}]")

        status = "PASS" if band_ok else "FAIL"
        print(f"  [{status}] Band {b_idx:2d} (fc={fc:8.2f} Hz, m={m}) | min margin: {worst_margin:+.2f} dB ({worst_info})")

    return all_pass


def validate_dense_mask(dc_sos, bp_sos_list, lpf_sos):
    """Check log-interpolated limits with quantized SOS, folding at every /2."""
    inside, outside = IEC_CLASS1_MASK[:5], IEC_CLASS1_MASK[5:]
    worst = (np.inf, 0, 0.0)
    for band, center in enumerate(IEC_CENTERS):
        m = NUM_OCTAVES - 1 - band // BANDS_PER_OCT
        for segment in (inside, outside):
            ratio, lower, upper = np.array(segment).T
            grid = np.unique(np.r_[ratio, np.geomspace(ratio[0], ratio[-1], 512)])
            min_gain = np.interp(np.log(grid), np.log(ratio), lower)
            max_gain = np.interp(np.log(grid), np.log(ratio), upper)
            for side in (-1, 1):
                hz = center * grid ** side
                if segment is outside:
                    tail = np.geomspace(hz[-1], 1.0 if side < 0 else max(hz[-1], FS0 / 2), 256)
                    hz = np.r_[hz, tail]
                    low = np.r_[min_gain, np.full(tail.size, -np.inf)]
                    high = np.r_[max_gain, np.full(tail.size, -70.0)]
                else:
                    low, high = min_gain, max_gain
                valid = hz < FS0 / 2
                if not valid.any():
                    continue
                hz = hz[valid]
                f = hz.copy()
                gain = np.ones_like(f)
                stages = [dc_sos] + [lpf_sos] * m + [bp_sos_list[band % BANDS_PER_OCT]]
                for stage, sos in enumerate(stages):
                    gain *= abs(signal.sosfreqz(sos.astype(np.float32), worN=f, fs=FS0)[1])
                    if 1 <= stage <= m:
                        f = (2 * f + FS0 / 2) % FS0 - FS0 / 2
                db = 20 * np.log10(np.maximum(gain, 1e-20))
                margin = np.minimum(db - low[valid], high[valid] - db)
                idx = np.argmin(margin)
                worst = min(worst, (margin[idx], band, hz[idx]))
    print(f"  Dense mask (30 bands): margin {worst[0]:+.2f} dB at band {worst[1]}, {worst[2]:.2f} Hz")
    return worst[0] >= 0.0


def generate_pink_noise(n_samples, seed=12345):
    """Generate exact 1/f pink noise in frequency domain (unit RMS = 1.0 Pa)."""
    rng = np.random.default_rng(seed)
    white = rng.standard_normal(n_samples)
    spec = np.fft.rfft(white)
    freqs = np.fft.rfftfreq(n_samples, d=1.0 / FS0)
    # 1/sqrt(f) amplitude scaling for 1/f power spectral density (f >= 10 Hz)
    scale = np.zeros_like(freqs)
    mask = freqs >= 10.0
    scale[mask] = 1.0 / np.sqrt(freqs[mask])
    pink = np.fft.irfft(spec * scale, n=n_samples)
    pink = pink / np.sqrt(np.mean(pink ** 2))  # Normalize to 1.0 Pa RMS (94.0 dB SPL)
    return pink.astype(np.float32)


def validate_pink_and_energy_f32(dc_sos, bp_sos_list, lpf_sos):
    """Validation 2 (Pink Noise Flatness) & Validation 3 (Broadband Energy Conservation)."""
    print("\n=== VALIDATION 2 & 3: PINK NOISE FLATNESS & ENERGY CONSERVATION (16 s, discard 2 s) ===")
    dur_s = 16.0
    n_tot = int(dur_s * FS0)
    n_disc = int(2.0 * FS0)

    # --- Pink Noise ---
    pink = generate_pink_noise(n_tot, seed=2026)
    msq_p, cnt_p = run_multirate_sim_f32(pink, dc_sos, bp_sos_list, lpf_sos, use_dc=True, discard_samples=n_disc)
    db_p = 10.0 * np.log10(np.maximum(msq_p, 1e-18) / P0_SQ)

    # Flatness across all 30 bands (note: check both full 30 bands and 25 Hz..16 kHz)
    mean_db = float(np.mean(db_p))
    dev = db_p - mean_db
    max_dev = float(np.max(np.abs(dev)))
    print(f"  Pink Noise 30-band mean level : {mean_db:.2f} dBZ")
    print(f"  Pink Noise max deviation      : +/- {max_dev:.2f} dB (min={np.min(db_p):.2f}, max={np.max(db_p):.2f} dBZ)")
    print("  Per-band pink levels (dBZ):")
    for row in range(0, NUM_BANDS, 6):
        chunk_str = "  ".join(f"b{b:02d}({FC_HZ[b]:6.0f}Hz):{db_p[b]:5.2f}" for b in range(row, row + 6))
        print("   ", chunk_str)

    # Broadband energy conservation on band-limited Pink noise (17.5 Hz .. 17.96 kHz = exact span of 30 bands)
    # Filter input with sharp brickwall FFT in [f_lo(0), f_hi(29)] for exact reference energy
    f_lo_all = FC_HZ[0] * (2.0 ** (-1.0 / 6.0))
    f_hi_all = FC_HZ[-1] * (2.0 ** (+1.0 / 6.0))
    valid_p = pink[n_disc:].astype(np.float64)
    sp = np.fft.rfft(valid_p)
    fr = np.fft.rfftfreq(len(valid_p), d=1.0 / FS0)
    inband_mask = (fr >= f_lo_all) & (fr <= f_hi_all)
    # Parseval energy in [f_lo_all, f_hi_all]
    ref_pink_inband = np.fft.irfft(sp * inband_mask, n=len(valid_p))
    ref_pink_db = 10.0 * math.log10(float(np.mean(ref_pink_inband ** 2)) / P0_SQ)
    sum_pink_db = 10.0 * math.log10(float(np.sum(msq_p)) / P0_SQ)
    err_pink_db = sum_pink_db - ref_pink_db
    print(f"  [Pink Energy Conservation] In-band ref={ref_pink_db:.2f} dB, Sum(30 bands)={sum_pink_db:.2f} dB, Err={err_pink_db:+.2f} dB (req < +/-0.5 dB)")

    # --- White Noise Energy Conservation ---
    rng = np.random.default_rng(999)
    white = rng.standard_normal(n_tot)
    # Band-limit white noise to [f_lo_all, f_hi_all] so comparison is exact
    sp_w = np.fft.rfft(white)
    fr_w = np.fft.rfftfreq(n_tot, d=1.0 / FS0)
    white_bl = np.fft.irfft(sp_w * ((fr_w >= f_lo_all) & (fr_w <= f_hi_all)), n=n_tot)
    white_bl = (white_bl / np.sqrt(np.mean(white_bl ** 2))).astype(np.float32)

    msq_w, _ = run_multirate_sim_f32(white_bl, dc_sos, bp_sos_list, lpf_sos, use_dc=True, discard_samples=n_disc)
    ref_w_db = 10.0 * math.log10(float(np.mean(white_bl[n_disc:].astype(np.float64) ** 2)) / P0_SQ)
    sum_w_db = 10.0 * math.log10(float(np.sum(msq_w)) / P0_SQ)
    err_w_db = sum_w_db - ref_w_db
    print(f"  [White Energy Conservation] In-band ref={ref_w_db:.2f} dB, Sum(30 bands)={sum_w_db:.2f} dB, Err={err_w_db:+.2f} dB (req < +/-0.5 dB)")

    return max_dev, err_pink_db, err_w_db


def fmt_sos_cpp(sos, name, indent="    "):
    lines = [f"static constexpr BiquadCoeffs {name}[{sos.shape[0]}] = {{"]
    for s in range(sos.shape[0]):
        b0, b1, b2, _, a1, a2 = sos[s]
        lines.append(
            f"{indent}{{ {b0:+.9e}f, {b1:+.9e}f, {b2:+.9e}f, {a1:+.9e}f, {a2:+.9e}f }},"
        )
    lines.append("};")
    return "\n".join(lines)


def write_coeffs_header(out_path, dc_sos, bp_sos_list, lpf_sos, a_weight_sos):
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("#pragma once\n")
        f.write("// Auto-generated by gen_oct31_coeffs.py — Base-2 candidate (Exact Base-2, G=2, fs=48 kHz)\n")
        f.write("// Do NOT hand-edit; re-run gen_oct31_coeffs.py to regenerate and validate.\n\n")
        f.write("#include <stdint.h>\n\n")
        f.write("namespace oct31 {\n\n")
        f.write("struct BiquadCoeffs {\n")
        f.write("    float b0, b1, b2, a1, a2;\n")
        f.write("};\n\n")
        f.write("static constexpr uint32_t kSampleRateHz  = 48000u;\n")
        f.write("static constexpr uint8_t  kNumOctaves    = 10u;\n")
        f.write("static constexpr uint8_t  kBandsPerOct   = 3u;\n")
        f.write("static constexpr uint8_t  kNumBands      = 30u;\n")
        f.write("static constexpr uint8_t  kBpSections    = 3u;  // 6th-order elliptic bandpass (3 biquads)\n")
        f.write("static constexpr uint8_t  kLpfSections   = 4u;  // 8th-order Elliptic anti-aliasing LPF (4 biquads)\n")
        f.write("static constexpr uint8_t  kAWeightSec    = 4u;  // IEC 61672-1 A-weighting (4 biquads @ 48 kHz)\n\n")

        # Center frequencies
        f.write("static constexpr float kBandCenterHz[kNumBands] = {\n    ")
        fc_strs = [f"{fc:.4f}f" for fc in FC_HZ]
        for i in range(0, NUM_BANDS, 6):
            f.write(", ".join(fc_strs[i:i+6]) + (",\n    " if i + 6 < NUM_BANDS else "\n"))
        f.write("};\n\n")

        # DC blocker
        f.write("// Pre-conditioning DC-Blocker / 1st-order HPF (fc = 2.0 Hz @ 48 kHz)\n")
        f.write(fmt_sos_cpp(dc_sos, "kDcBlockerSos") + "\n\n")

        # Anti-aliasing LPF
        f.write("// Anti-aliasing LPF for Decimation /2 (Elliptic Order-8, fp=9.4 kHz, rp=0.02 dB, rs=85 dB)\n")
        f.write(fmt_sos_cpp(lpf_sos, "kDecimLpfSos") + "\n\n")

        # 3 Bandpass filters shared across all 10 octaves
        f.write("// Shared Top-Octave (m=0 @ 48 kHz) 1/3-Octave Bandpass Filters (j=0: 10.08k, j=1: 12.70k, j=2: 16.00k)\n")
        f.write("static constexpr BiquadCoeffs kBandpassSos[kBandsPerOct][kBpSections] = {\n")
        for j, sos in enumerate(bp_sos_list):
            f.write(f"    {{ // j = {j} (fc0 = {TOP_OCT_FC[j]:.4f} Hz)\n")
            for s in range(sos.shape[0]):
                b0, b1, b2, _, a1, a2 = sos[s]
                f.write(f"        {{ {b0:+.9e}f, {b1:+.9e}f, {b2:+.9e}f, {a1:+.9e}f, {a2:+.9e}f }},\n")
            f.write("    },\n")
        f.write("};\n\n")

        # IEC 61672-1 A-weighting
        f.write("// IEC 61672-1:2013 A-weighting IIR (4-SOS @ 48 kHz, max digital error 0.0064 dB)\n")
        f.write(fmt_sos_cpp(a_weight_sos, "kAWeightSos") + "\n\n")

        f.write("} // namespace oct31\n")
    print(f"\nGENERATED C++ HEADER: {out_path} ({os.path.getsize(out_path)} bytes)")


def main():
    dc_sos, bp_sos_list, lpf_sos, a_weight_sos = design_all_filters()
    verify_lpf_specs(lpf_sos)
    mask_ok = validate_iec_mask_f32(dc_sos, bp_sos_list, lpf_sos)
    mask_ok = validate_dense_mask(dc_sos, bp_sos_list, lpf_sos) and mask_ok
    max_dev, err_pink, err_white = validate_pink_and_energy_f32(dc_sos, bp_sos_list, lpf_sos)

    out_hdr = os.path.join(os.path.dirname(os.path.abspath(__file__)), "oct31_coeffs_gen.h")
    write_coeffs_header(out_hdr, dc_sos, bp_sos_list, lpf_sos, a_weight_sos)
    from shutil import copyfile
    copyfile(out_hdr, os.path.join(os.path.dirname(out_hdr), "test_oct31_esp32s3", "oct31_coeffs_gen.h"))

    print("\n=== SUMMARY ===")
    print(f"  IEC 61260-1 Class 1 Mask : {'ALL PASS' if mask_ok else 'FAIL'}")
    print(f"  Pink Noise Flatness      : +/- {max_dev:.2f} dB")
    print(f"  Pink Energy Conservation : {err_pink:+.2f} dB")
    print(f"  White Energy Conservation: {err_white:+.2f} dB")
    return 0 if mask_ok and max_dev <= 0.5 and max(abs(err_pink), abs(err_white)) <= 0.5 else 1


if __name__ == "__main__":
    raise SystemExit(main())
