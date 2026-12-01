#!/usr/bin/env python3
"""
audit_frequency.py — Audit rantai frekuensi software (tanpa mikrofon).

Menguji dengan sinyal sintetis:
  1. Respon filter IIR di ESP32 (INMP441 EQ + DC blocker) di tiap pita
  2. Tabel pembobotan A dan C di main.py vs rumus IEC 61672-1
  3. OctaveFilterBank: sinus 94 dB SPL di tiap frekuensi tengah -> level pita & tetangga
  4. Efek faktor downsampling (clip 50 vs 500) dan filter yang di-reset tiap detik
  5. White noise & pink noise -> bentuk spektrum yang diharapkan

Jalankan di folder yang sama dengan main.py:
    python3 audit_frequency.py
"""
import numpy as np
from scipy import signal

import main as M
import octave_filter as OF

FS = M.SAMPLE_RATE
rng = np.random.default_rng(1)


def iec_weight(f, kind):
    """IEC 61672-1 analytic A/C weighting (dB)."""
    f = np.asarray(f, float)
    f1, f2, f3, f4 = 20.598997, 107.65265, 737.86223, 12194.217
    if kind == 'A':
        ra = (f4**2 * f**4) / ((f**2 + f1**2) * np.sqrt((f**2 + f2**2) * (f**2 + f3**2)) * (f**2 + f4**2))
        return 20 * np.log10(ra) + 2.00
    rc = (f4**2 * f**2) / ((f**2 + f1**2) * (f**2 + f4**2))
    return 20 * np.log10(rc) + 0.06


def bank(clip=None):
    """OctaveFilterBank seperti di main.py, opsional dengan batas faktor downsampling lain."""
    if clip is None:
        return M.OctaveFilterBank(FS, M.OCTAVE_FRACTION, M.OCTAVE_ORDER, M.FREQ_LIMITS)
    orig = OF._downsamplingfactor
    OF._downsamplingfactor = lambda freq, fs: np.clip(
        np.floor((fs / 2.5) / np.array(freq)).astype(int), 1, clip)
    try:
        return M.OctaveFilterBank(FS, M.OCTAVE_FRACTION, M.OCTAVE_ORDER, M.FREQ_LIMITS)
    finally:
        OF._downsamplingfactor = orig


def sine_94(f, seconds=1.0, phase=0.0):
    """Sinus dengan level 94 dB SPL menurut definisi datasheet (-26 dBFS = puncak sinus)."""
    t = np.arange(int(FS * seconds)) / FS
    return M.MIC_REF_AMPL * np.sin(2 * np.pi * f * t + phase)


def main():
    fb = bank()
    fc = np.array(fb.freq)
    print(f"Pita: {len(fc)} ({fc[0]:.1f} .. {fc[-1]:.0f} Hz)   MIC_OFFSET_DB={M.MIC_OFFSET_DB}")
    print("Faktor downsampling:", list(fb._resample_factors))

    # 1. ESP32 IIR filters (koefisien dari edge.cpp, tanda a1/a2 dibalik seperti di sos-iir-filter.h)
    print("\n=== 1. Filter IIR di ESP32 (INMP441 EQ x DC blocker) ===")
    g, b1, b2, a1, a2 = 1.002293656656743, -1.984311050946219, 0.984433168289200, 1.988892905899653, -0.988954249933127
    eq = (g * np.array([1, b1, b2]), np.array([1, -a1, -a2]))
    dc = (np.array([1, -1.0]), np.array([1, -0.999975]))
    _, h1 = signal.freqz(*eq, worN=fc, fs=FS)
    _, h2 = signal.freqz(*dc, worN=fc, fs=FS)
    hdb = 20 * np.log10(np.abs(h1 * h2))
    print("  " + "  ".join(f"{f:.0f}:{v:+.1f}" for f, v in zip(fc, hdb)))

    # 2. Weighting tables
    print("\n=== 2. Tabel pembobotan vs IEC 61672-1 (selisih = main.py - IEC) ===")
    for kind, tab in (('A', M.A_WEIGHTING_CORRECTIONS), ('C', M.C_WEIGHTING_CORRECTIONS)):
        ref = iec_weight(fc, kind)
        err = tab - ref
        bad = [(f, t, r) for f, t, r, e in zip(fc, tab, ref, err) if abs(e) > 0.15]
        print(f"  {kind}: selisih maks {np.max(np.abs(err)):.1f} dB"
              + ("  OK" if not bad else "  <-- SALAH di: " + ", ".join(
                  f"{f:.0f}Hz ({t:+.1f} vs {r:+.1f})" for f, t, r in bad)))

    # 3. Sinus 94 dB di tiap frekuensi tengah
    print("\n=== 3. Sinus 94 dB SPL di tiap pita (1 detik, filter di-reset seperti main.py) ===")
    print("  fc      pita_sendiri  tetangga_maks  LZeq_total")
    worst = []
    for k, f in enumerate(fc):
        lev = fb.filter_signal_to_leq_bands(sine_94(f, phase=rng.uniform(0, 2*np.pi)))
        own = lev[k]
        nb = max(lev[j] for j in (k - 1, k + 1) if 0 <= j < len(lev))
        tot = 10 * np.log10(np.sum(10 ** (lev / 10)))
        worst.append(own)
        print(f"  {f:7.1f}  {own:7.2f}       {nb:7.2f}       {tot:7.2f}")
    worst = np.array(worst)
    print(f"  -> level pita sendiri: min {worst.min():.2f}, maks {worst.max():.2f} dB "
          f"(ideal 94.00{' dengan offset ' + str(M.MIC_OFFSET_DB) if M.MIC_OFFSET_DB else ''})")

    # 4. Downsampling clip & reset per detik
    print("\n=== 4. Pita rendah: clip faktor 500 (repo) vs 50 (Pi), dan filter kontinu vs reset ===")
    fb50 = bank(clip=50)
    print("  fc     clip500/reset  clip50/reset   kontinu(5 s, detik ke-3)")
    for k, f in enumerate(fc[:8]):
        x1 = sine_94(f)
        l500 = fb.filter_signal_to_leq_bands(x1)[k]
        l50 = fb50.filter_signal_to_leq_bands(x1)[k]
        # kontinu: filter 5 detik penuh, ambil energi detik ke-3 saja
        sos, down = fb50.sos_filters[k], fb50._resample_factors[k]
        x5 = sine_94(f, 5.0)
        sd = signal.resample_poly(x5, 1, down) if down > 1 else x5
        y = signal.sosfilt(sos, sd)
        n = len(y) // 5
        rms = np.sqrt(np.mean(y[2*n:3*n] ** 2))
        lc = M.MIC_OFFSET_DB + M.MIC_REF_DB + 20 * np.log10(rms / M.MIC_REF_AMPL)
        print(f"  {f:6.1f}   {l500:7.2f}        {l50:7.2f}        {lc:7.2f}")

    # 5. Noise
    print("\n=== 5. Noise: white harus naik ~1 dB/pita, pink harus datar ===")
    w = rng.normal(0, 1e5, FS)
    W = np.fft.rfft(rng.normal(0, 1, FS))
    fr = np.fft.rfftfreq(FS, 1 / FS)
    W[1:] /= np.sqrt(fr[1:])
    W[0] = 0
    p = np.fft.irfft(W)
    p *= 1e5 / np.std(p)
    for name, x in (('white', w), ('pink', p)):
        lev = fb.filter_signal_to_leq_bands(x)
        slope = np.polyfit(np.arange(len(lev))[3:-2], lev[3:-2], 1)[0]
        print(f"  {name:5s}: kemiringan {slope:+.2f} dB/pita   "
              + "  ".join(f"{v:.0f}" for v in lev))


if __name__ == '__main__':
    main()
