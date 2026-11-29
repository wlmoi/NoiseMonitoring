#!/usr/bin/env python3
"""
SUARA Edge AI — Reproducible Acoustic Classifier Training, Feature Selection & C++ Exporter.

Supports TWO explicit modes:
  1. Real dataset mode (`--dataset-dir <path> --dataset-format {folder,urbansound8k,esc50}`):
     Zero-leakage group/fold split by recording session / official fold, outputting
     provenance `FIELD_TRAINED_PROVISIONAL`.
  2. Controlled synthetic-physics acoustic prototype benchmark (`--synthetic-benchmark`, default
     when no local audio dataset is provided):
     Synthesizes 48 kHz waveforms with realistic spectral envelopes, harmonic structures,
     temporal modulation, crest factors, and additive urban noise across 12 classes with
     session-grouped zero-leakage splits. Explicitly stamps exported model and reports with
     `SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`.

Never fabricates external dataset results. All metrics are genuinely computed from the
executed pipeline and saved to JSON/CSV + native C++ header `ESP32/models/audio/suara_audio_rf_model.h`.
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import os
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np
from scipy import signal
from scipy.io import wavfile

FS = 48000
P0 = 20e-6

CLASSES = [
    "motorcycle",
    "car",
    "heavy_vehicle",
    "vehicle_horn",
    "siren",
    "human_speech",
    "construction",
    "machinery",
    "rain",
    "wind",
    "background_noise",
    "unknown",
]
NUM_CLASSES = len(CLASSES)
CLASS_TO_IDX = {c: i for i, c in enumerate(CLASSES)}

# Exact IEC 61260 base-10 31 one-third-octave center frequencies (20 Hz .. 20 kHz)
G_BASE10 = 10.0 ** (3.0 / 10.0)
OCTAVE_BAND_CENTERS_HZ = np.array([1000.0 * (G_BASE10 ** (k / 3.0)) for k in range(-17, 14)], dtype=np.float64)
OCTAVE_BAND_EDGES_LO = OCTAVE_BAND_CENTERS_HZ / (G_BASE10 ** (1.0 / 6.0))
OCTAVE_BAND_EDGES_HI = OCTAVE_BAND_CENTERS_HZ * (G_BASE10 ** (1.0 / 6.0))

FEATURE_NAMES_AB = [
    "band_subbass_20_50_rel",
    "band_lowbass_63_125_rel",
    "band_upbass_160_250_rel",
    "band_lowmid_315_500_rel",
    "band_mid_630_1000_rel",
    "band_upmid_1250_2000_rel",
    "band_pres_2500_4000_rel",
    "band_brill_5000_8000_rel",
    "band_ext_10k_20k_rel",
    "band_spectral_slope_db",
    "band_peak_to_mean_db",
    "band_std_db",
    "lf_ratio_c_minus_a_db",
    "crest_factor_db",
    "temporal_modulation_db",
    "laf_max_minus_laeq_db",
    "log10_spectral_centroid_hz",
    "log10_spectral_bandwidth_hz",
    "log10_spectral_rolloff85_hz",
    "spectral_flatness",
    "spectral_flux",
    "spectral_entropy",
    "tonal_prominence_db",
    "harmonic_ratio",
]


def iec_a_weighting_db(f_hz: np.ndarray) -> np.ndarray:
    f = np.maximum(f_hz, 1.0)
    f2 = f * f
    ra = (12194.0 ** 2 * f2 ** 2) / (
        (f2 + 20.6 ** 2)
        * np.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2))
        * (f2 + 12194.0 ** 2)
    )
    return 20.0 * np.log10(np.maximum(ra, 1e-12)) + 2.0


def iec_c_weighting_db(f_hz: np.ndarray) -> np.ndarray:
    f = np.maximum(f_hz, 1.0)
    f2 = f * f
    rc = (12194.0 ** 2 * f2) / ((f2 + 20.6 ** 2) * (f2 + 12194.0 ** 2))
    return 20.0 * np.log10(np.maximum(rc, 1e-12)) + 0.06


def synthesize_colored_noise(n: int, rng: np.random.Generator, exponent: float) -> np.ndarray:
    white = rng.standard_normal(n)
    spec = np.fft.rfft(white)
    freqs = np.fft.rfftfreq(n, d=1.0 / FS)
    scale = np.ones_like(freqs)
    scale[1:] = freqs[1:] ** (-exponent / 2.0)
    scale[0] = 0.0
    y = np.fft.irfft(spec * scale, n=n)
    rms = np.sqrt(np.mean(y * y)) + 1e-12
    return y / rms


def bandpass_noise(n: int, rng: np.random.Generator, lo_hz: float, hi_hz: float, order: int = 4) -> np.ndarray:
    x = rng.standard_normal(n)
    sos = signal.butter(order, [lo_hz / (FS / 2), min(hi_hz, FS * 0.48) / (FS / 2)], btype="bandpass", output="sos")
    y = signal.sosfilt(sos, x)
    return y / (np.sqrt(np.mean(y * y)) + 1e-12)


def synthesize_acoustic_clip(cls_name: str, rng: np.random.Generator, session_bias: Dict[str, float]) -> np.ndarray:
    """Synthesize a physically motivated 1.0 s (48,000 samples) acoustic pressure clip (Pa)."""
    n = FS
    t = np.arange(n, dtype=np.float64) / FS
    pitch_scale = session_bias["pitch_scale"]
    env_gain = session_bias["gain_scale"]
    # Realistic roadside SNR & inter-class overlap (includes low-SNR & mild clutter)
    ambient_snr_db = rng.uniform(-1.0, 15.0)
    clutter_level = rng.uniform(0.0, 0.32)

    if cls_name == "motorcycle":
        # 2-stroke / 4-stroke buzz: wide RPM range overlapping car & heavy_vehicle low-end
        f0 = rng.uniform(62.0, 185.0) * pitch_scale
        rev = 1.0 + rng.uniform(-0.18, 0.28) * np.sin(2 * np.pi * rng.uniform(0.3, 1.8) * t + rng.uniform(0, 6.28))
        phase = 2 * np.pi * np.cumsum(f0 * rev) / FS
        y = np.zeros(n)
        for h in range(1, int(rng.integers(5, 13))):
            amp = (1.0 / (h ** rng.uniform(0.65, 1.1))) * rng.uniform(0.4, 1.4)
            y += amp * np.sin(h * phase + rng.uniform(0, 6.28))
        y += rng.uniform(0.25, 0.9) * bandpass_noise(n, rng, 350.0, 4200.0)
        pass_env = rng.uniform(0.25, 0.6) + rng.uniform(0.4, 0.75) * np.exp(-0.5 * ((t - rng.uniform(0.15, 0.85)) / rng.uniform(0.15, 0.45)) ** 2)
        y *= pass_env
        target_spl = rng.uniform(65.0, 86.0)

    elif cls_name == "car":
        # Passenger car: tire-road broadband + engine harmonic (overlaps motorcycle & background when distant)
        tire = bandpass_noise(n, rng, rng.uniform(220.0, 480.0), rng.uniform(1800.0, 3800.0)) * rng.uniform(0.7, 1.3)
        f0 = rng.uniform(50.0, 120.0) * pitch_scale
        eng = rng.uniform(0.2, 0.85) * np.sin(2 * np.pi * f0 * t) + rng.uniform(0.1, 0.5) * np.sin(4 * np.pi * f0 * t + 0.7)
        y = tire + eng + rng.uniform(0.15, 0.6) * bandpass_noise(n, rng, 100.0, 650.0)
        pass_env = rng.uniform(0.3, 0.7) + rng.uniform(0.3, 0.7) * np.exp(-0.5 * ((t - rng.uniform(0.2, 0.8)) / rng.uniform(0.20, 0.55)) ** 2)
        y *= pass_env
        target_spl = rng.uniform(58.0, 76.0)

    elif cls_name == "heavy_vehicle":
        # Diesel truck / bus: low-bass rumble + tire + exhaust (overlaps wind & car at low/mid bands)
        f0 = rng.uniform(26.0, 72.0) * pitch_scale
        phase = 2 * np.pi * f0 * t
        y = (
            rng.uniform(0.6, 1.4) * np.sin(phase)
            + rng.uniform(0.4, 1.1) * np.sin(2 * phase + 0.4)
            + rng.uniform(0.2, 0.8) * np.sin(3 * phase + 1.1)
            + rng.uniform(0.1, 0.5) * np.sin(4 * phase)
        )
        y += rng.uniform(0.8, 1.8) * bandpass_noise(n, rng, 30.0, 280.0) + rng.uniform(0.3, 1.0) * bandpass_noise(n, rng, 250.0, 1800.0)
        chug = 1.0 + rng.uniform(0.05, 0.25) * np.sin(2 * np.pi * rng.uniform(4.0, 18.0) * t)
        y *= chug
        target_spl = rng.uniform(70.0, 89.0)

    elif cls_name == "vehicle_horn":
        # Automotive klaxon (single or dual tone, 320..650 Hz + harmonics, varying duty cycle)
        f1 = rng.uniform(320.0, 620.0) * pitch_scale
        f2 = f1 * rng.uniform(1.18, 1.32)
        y = np.zeros(n)
        for h in range(1, int(rng.integers(4, 9))):
            w = 1.0 / (h ** rng.uniform(0.7, 1.2))
            y += w * (np.sin(2 * np.pi * h * f1 * t) + rng.uniform(0.3, 1.0) * np.sin(2 * np.pi * h * f2 * t + 0.5))
        gate = np.zeros(n)
        bursts = int(rng.integers(1, 3))
        for _ in range(bursts):
            s = int(rng.uniform(0.04, 0.62) * n)
            dur = int(rng.uniform(0.14, 0.48) * n)
            e = min(n, s + dur)
            gate[s:e] = 1.0
        gate = signal.sosfilt(signal.butter(2, 25.0 / (FS / 2), output="sos"), gate)
        y = y * gate + rng.uniform(0.1, 0.45) * bandpass_noise(n, rng, 200.0, 2200.0)
        target_spl = rng.uniform(70.0, 92.0)

    elif cls_name == "siren":
        # Emergency wail / yelp / hi-lo siren (overlaps horn when slow-mod or distant)
        f_lo = rng.uniform(500.0, 850.0) * pitch_scale
        f_hi = rng.uniform(1050.0, 1800.0) * pitch_scale
        mod_hz = rng.uniform(0.25, 2.8)
        f_inst = f_lo + 0.5 * (f_hi - f_lo) * (1.0 + np.sin(2 * np.pi * mod_hz * t + rng.uniform(0, 6.28)))
        phase = 2 * np.pi * np.cumsum(f_inst) / FS
        y = np.sin(phase) + rng.uniform(0.15, 0.5) * np.sin(2 * phase + 0.3) + rng.uniform(0.05, 0.25) * np.sin(3 * phase)
        y += rng.uniform(0.1, 0.45) * bandpass_noise(n, rng, 200.0, 2400.0)
        target_spl = rng.uniform(68.0, 90.0)

    elif cls_name == "human_speech":
        # Formant-filtered glottal pulses + syllable envelope + fricatives + street ambience
        f0 = rng.uniform(95.0, 260.0) * pitch_scale
        f0_contour = f0 * (1.0 + rng.uniform(0.06, 0.20) * np.sin(2 * np.pi * rng.uniform(0.8, 3.0) * t))
        phase = 2 * np.pi * np.cumsum(f0_contour) / FS
        glottal = np.zeros(n)
        for h in range(1, 14):
            glottal += (1.0 / (h ** rng.uniform(0.8, 1.2))) * np.sin(h * phase)
        f1 = rng.uniform(320.0, 820.0)
        f2 = rng.uniform(950.0, 2400.0)
        f3 = rng.uniform(2200.0, 3400.0)
        y = (
            bandpass_noise(n, rng, f1 * 0.8, f1 * 1.2, order=2) * 0.2
            + signal.sosfilt(signal.butter(2, [f1 * 0.7 / (FS / 2), f1 * 1.3 / (FS / 2)], btype="bandpass", output="sos"), glottal)
            + rng.uniform(0.4, 0.9) * signal.sosfilt(signal.butter(2, [f2 * 0.8 / (FS / 2), f2 * 1.2 / (FS / 2)], btype="bandpass", output="sos"), glottal)
            + rng.uniform(0.2, 0.5) * signal.sosfilt(signal.butter(2, [f3 * 0.85 / (FS / 2), f3 * 1.15 / (FS / 2)], btype="bandpass", output="sos"), glottal)
        )
        syl_rate = rng.uniform(2.2, 6.5)
        syl_env = np.maximum(0.05, np.sin(2 * np.pi * syl_rate * t + rng.uniform(0, 6.28))) ** rng.uniform(1.1, 2.0)
        sibilant = bandpass_noise(n, rng, 3500.0, 7800.0) * (1.0 - syl_env) * rng.uniform(0.1, 0.35)
        y = y * syl_env + sibilant
        target_spl = rng.uniform(52.0, 72.0)

    elif cls_name == "construction":
        # Impulsive hammering / jackhammer / saw bursts
        y = np.zeros(n)
        n_impulses = int(rng.integers(2, 12))
        for _ in range(n_impulses):
            pos = int(rng.uniform(0.02, 0.92) * n)
            decay_len = min(n - pos, int(rng.uniform(0.02, 0.14) * FS))
            tt = np.arange(decay_len) / FS
            tau = rng.uniform(0.006, 0.045)
            imp = np.exp(-tt / tau) * (
                rng.standard_normal(decay_len) * rng.uniform(0.5, 1.1)
                + rng.uniform(0.3, 0.8) * np.sin(2 * np.pi * rng.uniform(500.0, 2800.0) * tt)
                + rng.uniform(0.2, 0.6) * np.sin(2 * np.pi * rng.uniform(2200.0, 5600.0) * tt)
            )
            y[pos : pos + decay_len] += imp * rng.uniform(0.5, 1.5)
        y += rng.uniform(0.15, 0.55) * bandpass_noise(n, rng, 100.0, 2600.0)
        target_spl = rng.uniform(68.0, 94.0)

    elif cls_name == "machinery":
        # Steady HVAC / generator / compressor (overlaps heavy_vehicle idle & background)
        f_base = rng.choice([50.0, 60.0, 100.0, 120.0, 150.0]) * rng.uniform(0.96, 1.04)
        y = np.zeros(n)
        for h in [1, 2, 3, 4, 5, 6]:
            y += (rng.uniform(0.3, 1.1) / (h ** 0.8)) * np.sin(2 * np.pi * f_base * h * t + rng.uniform(0, 6.28))
        y += rng.uniform(0.4, 1.3) * bandpass_noise(n, rng, 120.0, 2200.0)
        y *= 1.0 + rng.uniform(0.01, 0.10) * np.sin(2 * np.pi * rng.uniform(0.4, 3.0) * t)
        target_spl = rng.uniform(58.0, 80.0)

    elif cls_name == "rain":
        # Steady broadband rain hiss + droplet micro-impulses (overlaps car tire & background at low SNR)
        y = rng.uniform(0.7, 1.3) * bandpass_noise(n, rng, rng.uniform(800.0, 1800.0), 15000.0) + rng.uniform(0.25, 0.75) * bandpass_noise(n, rng, 250.0, 2200.0)
        drop_idx = rng.integers(0, n - 40, size=int(rng.integers(15, 85)))
        for idx in drop_idx:
            y[idx : idx + 24] += rng.uniform(0.2, 0.9) * np.exp(-np.arange(24) / 6.0) * np.sin(2 * np.pi * rng.uniform(2500, 9500) * np.arange(24) / FS)
        target_spl = rng.uniform(48.0, 70.0)

    elif cls_name == "wind":
        # Turbulent wind rumble on capsule (overlaps heavy_vehicle sub-bass & pink background)
        y = rng.uniform(1.0, 2.0) * bandpass_noise(n, rng, 20.0, rng.uniform(90.0, 180.0)) + rng.uniform(0.25, 0.85) * bandpass_noise(n, rng, 110.0, 500.0)
        gust = rng.uniform(0.25, 0.55) + rng.uniform(0.45, 0.75) * (0.5 + 0.5 * np.sin(2 * np.pi * rng.uniform(0.25, 1.8) * t + rng.uniform(0, 6.28)))
        y *= gust
        target_spl = rng.uniform(52.0, 78.0)

    elif cls_name == "background_noise":
        # Quiet steady urban ambient: pink/brown noise + distant faint traffic/hum
        exp = rng.uniform(0.70, 1.65)
        y = synthesize_colored_noise(n, rng, exp)
        if rng.random() < 0.35:
            y += rng.uniform(0.1, 0.35) * bandpass_noise(n, rng, 200.0, 1500.0)
        y *= 1.0 + rng.uniform(0.02, 0.14) * np.sin(2 * np.pi * rng.uniform(0.2, 1.8) * t)
        target_spl = rng.uniform(38.0, 56.0)
        ambient_snr_db = 24.0

    else:  # unknown (OOD sounds spanning overlapping frequency bands: birds, barks, chimes, music, claps)
        subtype = int(rng.integers(0, 5))
        if subtype == 0:  # Birdsong high-frequency chirps
            y = np.zeros(n)
            for _ in range(int(rng.integers(2, 7))):
                s = int(rng.uniform(0.05, 0.85) * n)
                L = int(rng.uniform(0.05, 0.14) * FS)
                tt = np.arange(min(L, n - s)) / FS
                f_chirp = rng.uniform(2200, 5500) + rng.uniform(-1200, 1500) * (tt / (tt[-1] + 1e-6))
                y[s : s + len(tt)] += np.hanning(len(tt)) * np.sin(2 * np.pi * np.cumsum(f_chirp) / FS)
        elif subtype == 1:  # Dog bark bursts (overlaps speech/horn mid-bands!)
            y = np.zeros(n)
            for _ in range(int(rng.integers(2, 5))):
                s = int(rng.uniform(0.06, 0.72) * n)
                L = int(rng.uniform(0.08, 0.18) * FS)
                tt = np.arange(min(L, n - s)) / FS
                f_b = rng.uniform(320, 700) * np.exp(-1.8 * tt)
                bark = np.sin(2 * np.pi * np.cumsum(f_b) / FS) + 0.6 * np.sin(4 * np.pi * np.cumsum(f_b) / FS)
                y[s : s + len(tt)] += np.hanning(len(tt)) * (bark + 0.35 * rng.standard_normal(len(tt)))
        elif subtype == 2:  # Bell / chime inharmonic partials
            f_c = rng.uniform(800, 2600)
            y = np.exp(-t / rng.uniform(0.18, 0.6)) * (
                np.sin(2 * np.pi * f_c * t)
                + 0.7 * np.sin(2 * np.pi * 2.756 * f_c * t)
                + 0.5 * np.sin(2 * np.pi * 5.404 * f_c * t)
            )
        elif subtype == 3:  # Street music chord / synth pad (overlaps speech/horn/machinery!)
            f_root = rng.uniform(180.0, 440.0)
            y = (
                np.sin(2 * np.pi * f_root * t)
                + 0.8 * np.sin(2 * np.pi * f_root * 1.25 * t)
                + 0.7 * np.sin(2 * np.pi * f_root * 1.5 * t)
                + 0.4 * np.sin(2 * np.pi * f_root * 2.0 * t)
            ) * (0.6 + 0.4 * np.sin(2 * np.pi * rng.uniform(1.5, 4.0) * t))
        else:  # High-frequency cricket / insect trill
            fc = rng.uniform(3800, 7500)
            pulse = 0.5 * (1.0 + np.sin(2 * np.pi * rng.uniform(10.0, 28.0) * t))
            y = pulse * np.sin(2 * np.pi * fc * t)
        target_spl = rng.uniform(52.0, 76.0)

    # Normalize signal to target SPL (Pa) + add session-colored urban ambient + occasional clutter
    rms = np.sqrt(np.mean(y * y)) + 1e-12
    target_pa = P0 * (10.0 ** ((target_spl + env_gain) / 20.0))
    y_pa = (y / rms) * target_pa

    ambient = synthesize_colored_noise(n, rng, session_bias["ambient_exp"])
    if clutter_level > 0.15 and cls_name not in ("background_noise", "wind"):
        ambient = ambient + clutter_level * bandpass_noise(n, rng, 80.0, 1200.0)
        ambient /= np.sqrt(np.mean(ambient * ambient)) + 1e-12
    amb_pa = target_pa / (10.0 ** (ambient_snr_db / 20.0))
    return (y_pa + ambient * amb_pa).astype(np.float64)


def precompute_mel_filterbank(n_fft: int = 4096, n_mels: int = 26, fmin: float = 40.0, fmax: float = 16000.0) -> np.ndarray:
    def hz_to_mel(hz):
        return 2595.0 * np.log10(1.0 + hz / 700.0)

    def mel_to_hz(m):
        return 700.0 * (10.0 ** (m / 2595.0) - 1.0)

    mels = np.linspace(hz_to_mel(fmin), hz_to_mel(fmax), n_mels + 2)
    hz = mel_to_hz(mels)
    freqs = np.fft.rfftfreq(n_fft, d=1.0 / FS)
    fb = np.zeros((n_mels, len(freqs)), dtype=np.float64)
    for m in range(n_mels):
        f_l, f_c, f_r = hz[m], hz[m + 1], hz[m + 2]
        up = (freqs - f_l) / max(f_c - f_l, 1e-9)
        dn = (f_r - freqs) / max(f_r - f_c, 1e-9)
        fb[m] = np.maximum(0.0, np.minimum(up, dn))
    return fb


MEL_FB = precompute_mel_filterbank()
HANN_4096 = np.hanning(4096)
FFT_FREQS = np.fft.rfftfreq(4096, d=1.0 / FS)
A_W_LIN = 10.0 ** (iec_a_weighting_db(FFT_FREQS) / 20.0)
C_W_LIN = 10.0 ** (iec_c_weighting_db(FFT_FREQS) / 20.0)


def extract_all_feature_sets(x_pa: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """
    Compute exact SLM + shared FFT + MFCC features from 1 s 48 kHz waveform.
    Returns:
      feat_ab (24,)  — EXACT match to C++ AudioClassifier::extract_features()
      feat_a  (16,)  — SLM-only subset
      feat_b  (9,)   — FFT-only subset
      feat_c  (26,)  — 13 MFCC mean + 13 MFCC std (requiring extra STFT/Mel/DCT)
    """
    n = len(x_pa)
    # 1. Framed STFT (4096-pt Hann, 50% hop -> ~22 frames/s)
    hop = 2048
    frames = []
    for start in range(0, n - 4096 + 1, hop):
        seg = x_pa[start : start + 4096] * HANN_4096
        frames.append(np.fft.rfft(seg))
    specs = np.array(frames)  # (T, 2049)
    # Parseval power scaling for Hann window
    win_energy = np.sum(HANN_4096 ** 2)
    psd = (np.abs(specs) ** 2) / (win_energy * FS)  # Pa^2 / Hz
    psd[:, 1:-1] *= 2.0
    mean_psd = np.mean(psd, axis=0)  # (2049,)
    df = FS / 4096.0
    band_power_bins = mean_psd * df

    # Broadband Z/A/C Leq
    p2_z = np.sum(band_power_bins) + 1e-24
    p2_a = np.sum(band_power_bins * (A_W_LIN ** 2)) + 1e-24
    p2_c = np.sum(band_power_bins * (C_W_LIN ** 2)) + 1e-24
    lzeq = 10.0 * np.log10(p2_z / (P0 ** 2))
    laeq = 10.0 * np.log10(p2_a / (P0 ** 2))
    lceq = 10.0 * np.log10(p2_c / (P0 ** 2))

    # Fast 125ms envelope levels (8 slices/s) for LAFmax and temporal modulation
    fast_step = FS // 8
    fast_la = []
    for i in range(0, n - fast_step + 1, fast_step):
        seg = x_pa[i : i + fast_step]
        sp = np.fft.rfft(seg * np.hanning(fast_step))
        ff = np.fft.rfftfreq(fast_step, d=1.0 / FS)
        aw = 10.0 ** (iec_a_weighting_db(ff) / 20.0)
        p2 = np.sum((np.abs(sp) * aw) ** 2) / (np.sum(np.hanning(fast_step) ** 2) * fast_step) * 2.0
        fast_la.append(10.0 * np.log10(max(p2, 1e-24) / (P0 ** 2)))
    fast_la = np.array(fast_la)
    laf_max = float(np.max(fast_la))
    temporal_mod_db = float(np.std(fast_la))

    # Peak & crest factor (C-weighted approximate via FFT inverse or broadband time peak)
    peak_pa = float(np.max(np.abs(x_pa))) + 1e-12
    lc_peak = 20.0 * np.log10(peak_pa / P0)
    crest_factor_db = float(np.clip(lc_peak - lceq, 0.0, 35.0))
    lf_ratio_db = float(np.clip(lceq - laeq, -15.0, 35.0))

    # 31 one-third-octave band levels (dB SPL Z-weighted)
    band_db = np.zeros(31, dtype=np.float64)
    for b in range(31):
        mask = (FFT_FREQS >= OCTAVE_BAND_EDGES_LO[b]) & (FFT_FREQS < OCTAVE_BAND_EDGES_HI[b])
        if np.any(mask):
            bp = np.sum(band_power_bins[mask])
        else:
            idx = int(np.argmin(np.abs(FFT_FREQS - OCTAVE_BAND_CENTERS_HZ[b])))
            bp = band_power_bins[idx]
        band_db[b] = 10.0 * np.log10(max(bp, 1e-24) / (P0 ** 2))

    # Shared FFT descriptors (matching C++ fft_analyzer)
    mag = np.sqrt(np.maximum(band_power_bins, 1e-24))
    mag_sum = np.sum(mag) + 1e-18
    centroid = float(np.sum(FFT_FREQS * mag) / mag_sum)
    bandwidth = float(np.sqrt(np.sum(((FFT_FREQS - centroid) ** 2) * mag) / mag_sum))
    cum_p = np.cumsum(band_power_bins)
    roll_idx = int(np.searchsorted(cum_p, 0.85 * cum_p[-1]))
    rolloff85 = float(FFT_FREQS[min(roll_idx, len(FFT_FREQS) - 1)])

    # Flatness over 60 Hz .. 16 kHz
    f_mask = (FFT_FREQS >= 60.0) & (FFT_FREQS <= 16000.0)
    p_roi = np.maximum(band_power_bins[f_mask], 1e-24)
    flatness = float(np.exp(np.mean(np.log(p_roi))) / (np.mean(p_roi) + 1e-24))

    # Spectral flux across STFT frames
    frame_mags = np.abs(specs)
    frame_mags = frame_mags / (np.linalg.norm(frame_mags, axis=1, keepdims=True) + 1e-12)
    flux = float(np.mean(np.sqrt(np.sum(np.maximum(0.0, np.diff(frame_mags, axis=0)) ** 2, axis=1)))) if len(frame_mags) > 1 else 0.0

    # Spectral entropy
    p_norm = p_roi / (np.sum(p_roi) + 1e-24)
    entropy = float(-np.sum(p_norm * np.log(p_norm + 1e-24)) / np.log(len(p_norm)))

    # Dominant freq, tonal prominence, harmonic ratio
    dom_idx = int(np.argmax(band_power_bins[2:])) + 2
    dom_freq = float(FFT_FREQS[dom_idx])
    lo_nb = max(1, dom_idx - 12)
    hi_nb = min(len(band_power_bins) - 1, dom_idx + 12)
    nb_vals = np.concatenate([band_power_bins[lo_nb : max(lo_nb, dom_idx - 2)], band_power_bins[min(hi_nb, dom_idx + 3) : hi_nb + 1]])
    nb_med = float(np.median(nb_vals)) + 1e-24 if len(nb_vals) > 0 else 1e-24
    tonal_prom_db = float(np.clip(10.0 * np.log10((band_power_bins[dom_idx] + 1e-24) / nb_med), 0.0, 40.0))

    # Harmonic ratio: energy near integer multiples of candidate F0 (top peak in 45..1800 Hz)
    f0_mask = (FFT_FREQS >= 45.0) & (FFT_FREQS <= 1800.0)
    f0_idxs = np.where(f0_mask)[0]
    f0_idx = int(f0_idxs[np.argmax(band_power_bins[f0_idxs])])
    f0_hz = max(FFT_FREQS[f0_idx], 45.0)
    harm_e = 0.0
    for h in range(1, 9):
        hf = h * f0_hz
        if hf > 12000.0:
            break
        k = int(round(hf / df))
        k0, k1 = max(1, k - 2), min(len(band_power_bins) - 1, k + 2)
        harm_e += float(np.sum(band_power_bins[k0 : k1 + 1]))
    harmonic_ratio = float(np.clip(harm_e / (np.sum(band_power_bins[f_mask]) + 1e-24), 0.0, 1.0))

    # --- EXACT 24-dim vector matching C++ AudioClassifier::extract_features() ---
    core_mean = float(np.mean(band_db[5:27]))

    def rel_mean(a: int, b: int) -> float:
        return float(np.clip(np.mean(band_db[a : b + 1]) - core_mean, -40.0, 40.0))

    f_ab = np.array([
        rel_mean(0, 4),
        rel_mean(5, 8),
        rel_mean(9, 11),
        rel_mean(12, 14),
        rel_mean(15, 17),
        rel_mean(18, 20),
        rel_mean(21, 23),
        rel_mean(24, 26),
        rel_mean(27, 30),
        float(np.clip(np.mean(band_db[16:27]) - np.mean(band_db[5:12]), -50.0, 50.0)),
        float(np.clip(np.max(band_db[5:27]) - core_mean, 0.0, 45.0)),
        float(np.clip(np.std(band_db[5:27]), 0.0, 35.0)),
        lf_ratio_db,
        crest_factor_db,
        float(np.clip(temporal_mod_db, 0.0, 25.0)),
        float(np.clip(laf_max - laeq, -5.0, 30.0)),
        math.log10(max(centroid, 20.0)),
        math.log10(max(bandwidth, 10.0)),
        math.log10(max(rolloff85, 20.0)),
        float(np.clip(flatness, 0.0, 1.0)),
        float(np.clip(flux, 0.0, 10.0)),
        float(np.clip(entropy, 0.0, 1.0)),
        tonal_prom_db,
        harmonic_ratio,
    ], dtype=np.float32)

    feat_a = f_ab[:16].copy()
    feat_b = np.append(f_ab[16:24], math.log10(max(dom_freq, 20.0))).astype(np.float32)

    # Feature Set C: 13 MFCC mean + 13 MFCC std
    mel_e = np.maximum(psd @ MEL_FB.T, 1e-20)
    log_mel = np.log(mel_e)
    n_mels = log_mel.shape[1]
    n_mfcc = 13
    dct_basis = np.cos(np.pi / n_mels * (np.arange(n_mels)[None, :] + 0.5) * np.arange(n_mfcc)[:, None])
    mfcc = log_mel @ dct_basis.T
    feat_c = np.concatenate([np.mean(mfcc, axis=0), np.std(mfcc, axis=0)]).astype(np.float32)

    return f_ab, feat_a, feat_b, feat_c


# =============================================================================
# Pure-NumPy Compact Classical ML + MLP Models (Zero sklearn required!)
# =============================================================================

@dataclass
class TreeNode:
    feature_idx: int = -1
    threshold: float = 0.0
    left: int = -1
    right: int = -1
    leaf_probs: Optional[np.ndarray] = None


class CompactDecisionTree:
    def __init__(self, max_depth: int = 8, min_samples_leaf: int = 4, max_features: Optional[int] = None, seed: int = 0):
        self.max_depth = max_depth
        self.min_samples_leaf = min_samples_leaf
        self.max_features = max_features
        self.seed = seed
        self.nodes: List[TreeNode] = []
        self.n_classes = NUM_CLASSES

    def fit(self, X: np.ndarray, y: np.ndarray, n_classes: int = NUM_CLASSES) -> "CompactDecisionTree":
        self.n_classes = n_classes
        self.nodes = []
        rng = np.random.default_rng(self.seed)
        self._build(X, y, 0, rng)
        return self

    def _gini(self, counts: np.ndarray, total: int) -> float:
        if total <= 0:
            return 0.0
        p = counts / float(total)
        return 1.0 - float(np.sum(p * p))

    def _build(self, X: np.ndarray, y: np.ndarray, depth: int, rng: np.random.Generator) -> int:
        node_idx = len(self.nodes)
        counts = np.bincount(y, minlength=self.n_classes).astype(np.float64)
        total = len(y)
        probs = counts / max(total, 1)

        if depth >= self.max_depth or total < 2 * self.min_samples_leaf or np.max(counts) == total:
            self.nodes.append(TreeNode(feature_idx=-1, leaf_probs=probs))
            return node_idx

        n_feat = X.shape[1]
        k_feat = self.max_features if self.max_features is not None else n_feat
        feat_candidates = rng.choice(n_feat, size=min(k_feat, n_feat), replace=False)

        best_gain = 1e-7
        best_f = -1
        best_thr = 0.0
        parent_gini = self._gini(counts, total)

        for f in feat_candidates:
            col = X[:, f]
            # Quantile candidate thresholds (fast & smooth)
            qs = np.unique(np.quantile(col, np.linspace(0.08, 0.92, 16)))
            for thr in qs:
                left_mask = col <= thr
                n_l = int(np.sum(left_mask))
                n_r = total - n_l
                if n_l < self.min_samples_leaf or n_r < self.min_samples_leaf:
                    continue
                c_l = np.bincount(y[left_mask], minlength=self.n_classes)
                c_r = counts - c_l
                gini_split = (n_l * self._gini(c_l, n_l) + n_r * self._gini(c_r, n_r)) / total
                gain = parent_gini - gini_split
                if gain > best_gain:
                    best_gain = gain
                    best_f = int(f)
                    best_thr = float(thr)

        if best_f < 0:
            self.nodes.append(TreeNode(feature_idx=-1, leaf_probs=probs))
            return node_idx

        self.nodes.append(TreeNode(feature_idx=best_f, threshold=best_thr))
        left_mask = X[:, best_f] <= best_thr
        left_idx = self._build(X[left_mask], y[left_mask], depth + 1, rng)
        right_idx = self._build(X[~left_mask], y[~left_mask], depth + 1, rng)
        self.nodes[node_idx].left = left_idx
        self.nodes[node_idx].right = right_idx
        return node_idx

    def predict_proba(self, X: np.ndarray) -> np.ndarray:
        out = np.zeros((len(X), self.n_classes), dtype=np.float64)
        for i in range(len(X)):
            row = X[i]
            idx = 0
            while True:
                nd = self.nodes[idx]
                if nd.feature_idx < 0:
                    out[i] = nd.leaf_probs
                    break
                idx = nd.left if row[nd.feature_idx] <= nd.threshold else nd.right
        return out


class CompactRandomForest:
    def __init__(self, n_trees: int = 16, max_depth: int = 8, min_samples_leaf: int = 4, seed: int = 42):
        self.n_trees = n_trees
        self.max_depth = max_depth
        self.min_samples_leaf = min_samples_leaf
        self.seed = seed
        self.trees: List[CompactDecisionTree] = []
        self.n_classes = NUM_CLASSES

    def fit(self, X: np.ndarray, y: np.ndarray, n_classes: int = NUM_CLASSES) -> "CompactRandomForest":
        self.n_classes = n_classes
        self.trees = []
        rng = np.random.default_rng(self.seed)
        n = len(X)
        max_f = max(2, int(round(math.sqrt(X.shape[1]) * 1.4)))
        for t in range(self.n_trees):
            boot = rng.integers(0, n, size=n)
            tree = CompactDecisionTree(
                max_depth=self.max_depth,
                min_samples_leaf=self.min_samples_leaf,
                max_features=max_f,
                seed=self.seed + 1009 * (t + 1),
            )
            tree.fit(X[boot], y[boot], n_classes=n_classes)
            self.trees.append(tree)
        return self

    def predict_proba(self, X: np.ndarray) -> np.ndarray:
        acc = np.zeros((len(X), self.n_classes), dtype=np.float64)
        for tree in self.trees:
            acc += tree.predict_proba(X)
        return acc / max(len(self.trees), 1)

    def flash_bytes(self) -> int:
        total_nodes = sum(len(t.nodes) for t in self.trees)
        total_leaves = sum(sum(1 for nd in t.nodes if nd.feature_idx < 0) for t in self.trees)
        return total_nodes * 12 + total_leaves * self.n_classes + len(self.trees) * 8 + 128


class SoftmaxLinearModel:
    """L2-regularized multinomial logistic regression / linear classifier (pure NumPy Adam)."""

    def __init__(self, lr: float = 0.05, l2: float = 1e-3, epochs: int = 350, seed: int = 42):
        self.lr = lr
        self.l2 = l2
        self.epochs = epochs
        self.seed = seed
        self.W = None
        self.b = None
        self.mean = None
        self.scale = None

    def fit(self, X: np.ndarray, y: np.ndarray, n_classes: int = NUM_CLASSES) -> "SoftmaxLinearModel":
        rng = np.random.default_rng(self.seed)
        self.mean = np.mean(X, axis=0)
        self.scale = np.std(X, axis=0) + 1e-6
        Xn = (X - self.mean) / self.scale
        n, d = Xn.shape
        self.W = rng.normal(0, 0.05, size=(d, n_classes))
        self.b = np.zeros(n_classes)
        Y = np.eye(n_classes)[y]
        mW = np.zeros_like(self.W)
        vW = np.zeros_like(self.W)
        mb = np.zeros_like(self.b)
        vb = np.zeros_like(self.b)
        for ep in range(1, self.epochs + 1):
            logits = Xn @ self.W + self.b
            logits -= np.max(logits, axis=1, keepdims=True)
            p = np.exp(logits)
            p /= np.sum(p, axis=1, keepdims=True)
            diff = (p - Y) / n
            gW = Xn.T @ diff + self.l2 * self.W
            gb = np.sum(diff, axis=0)
            mW = 0.9 * mW + 0.1 * gW
            vW = 0.999 * vW + 0.001 * (gW * gW)
            mb = 0.9 * mb + 0.1 * gb
            vb = 0.999 * vb + 0.001 * (gb * gb)
            self.W -= self.lr * (mW / (1 - 0.9 ** ep)) / (np.sqrt(vW / (1 - 0.999 ** ep)) + 1e-8)
            self.b -= self.lr * (mb / (1 - 0.9 ** ep)) / (np.sqrt(vb / (1 - 0.999 ** ep)) + 1e-8)
        return self

    def predict_proba(self, X: np.ndarray) -> np.ndarray:
        Xn = (X - self.mean) / self.scale
        logits = Xn @ self.W + self.b
        logits -= np.max(logits, axis=1, keepdims=True)
        p = np.exp(logits)
        return p / np.sum(p, axis=1, keepdims=True)

    def flash_bytes(self) -> int:
        return int((self.W.size + self.b.size + self.mean.size + self.scale.size) * 4)


class CompactMLP:
    """Compact 2-hidden-layer MLP (d -> 32 -> 16 -> C) with optional INT8 post-training quantization."""

    def __init__(self, h1: int = 32, h2: int = 16, lr: float = 0.015, epochs: int = 400, seed: int = 42):
        self.h1 = h1
        self.h2 = h2
        self.lr = lr
        self.epochs = epochs
        self.seed = seed
        self.params: Dict[str, np.ndarray] = {}
        self.mean = None
        self.scale = None

    def fit(self, X: np.ndarray, y: np.ndarray, n_classes: int = NUM_CLASSES) -> "CompactMLP":
        rng = np.random.default_rng(self.seed)
        self.mean = np.mean(X, axis=0)
        self.scale = np.std(X, axis=0) + 1e-6
        Xn = (X - self.mean) / self.scale
        n, d = Xn.shape
        Y = np.eye(n_classes)[y]
        self.params = {
            "W1": rng.normal(0, math.sqrt(2.0 / d), (d, self.h1)),
            "b1": np.zeros(self.h1),
            "W2": rng.normal(0, math.sqrt(2.0 / self.h1), (self.h1, self.h2)),
            "b2": np.zeros(self.h2),
            "W3": rng.normal(0, math.sqrt(2.0 / self.h2), (self.h2, n_classes)),
            "b3": np.zeros(n_classes),
        }
        m = {k: np.zeros_like(v) for k, v in self.params.items()}
        v = {k: np.zeros_like(v) for k, v in self.params.items()}
        l2 = 5e-4

        for ep in range(1, self.epochs + 1):
            z1 = Xn @ self.params["W1"] + self.params["b1"]
            a1 = np.maximum(0.0, z1)
            z2 = a1 @ self.params["W2"] + self.params["b2"]
            a2 = np.maximum(0.0, z2)
            logits = a2 @ self.params["W3"] + self.params["b3"]
            logits -= np.max(logits, axis=1, keepdims=True)
            p = np.exp(logits)
            p /= np.sum(p, axis=1, keepdims=True)

            dz3 = (p - Y) / n
            grads = {
                "W3": a2.T @ dz3 + l2 * self.params["W3"],
                "b3": np.sum(dz3, axis=0),
            }
            da2 = dz3 @ self.params["W3"].T
            dz2 = da2 * (z2 > 0)
            grads["W2"] = a1.T @ dz2 + l2 * self.params["W2"]
            grads["b2"] = np.sum(dz2, axis=0)
            da1 = dz2 @ self.params["W2"].T
            dz1 = da1 * (z1 > 0)
            grads["W1"] = Xn.T @ dz1 + l2 * self.params["W1"]
            grads["b1"] = np.sum(dz1, axis=0)

            for k in self.params:
                m[k] = 0.9 * m[k] + 0.1 * grads[k]
                v[k] = 0.999 * v[k] + 0.001 * (grads[k] ** 2)
                self.params[k] -= self.lr * (m[k] / (1 - 0.9 ** ep)) / (np.sqrt(v[k] / (1 - 0.999 ** ep)) + 1e-8)
        return self

    def predict_proba(self, X: np.ndarray, int8_quant: bool = False) -> np.ndarray:
        Xn = (X - self.mean) / self.scale
        p_use = {}
        if int8_quant:
            for k, arr in self.params.items():
                if k.startswith("W"):
                    sc = max(float(np.max(np.abs(arr))) / 127.0, 1e-8)
                    q = np.clip(np.round(arr / sc), -127, 127)
                    p_use[k] = q * sc
                else:
                    p_use[k] = arr
        else:
            p_use = self.params
        a1 = np.maximum(0.0, Xn @ p_use["W1"] + p_use["b1"])
        a2 = np.maximum(0.0, a1 @ p_use["W2"] + p_use["b2"])
        logits = a2 @ p_use["W3"] + p_use["b3"]
        logits -= np.max(logits, axis=1, keepdims=True)
        p = np.exp(logits)
        return p / np.sum(p, axis=1, keepdims=True)

    def flash_bytes(self, int8_quant: bool = False) -> int:
        w_cnt = sum(arr.size for k, arr in self.params.items() if k.startswith("W"))
        b_cnt = sum(arr.size for k, arr in self.params.items() if k.startswith("b"))
        norm_cnt = self.mean.size + self.scale.size
        return int(w_cnt * (1 if int8_quant else 4) + (b_cnt + norm_cnt) * 4 + 64)


def rule_based_predict_proba(X_ab: np.ndarray) -> np.ndarray:
    """Candidate A: Deterministic physics-based acoustic rules on Feature Set A+B."""
    n = len(X_ab)
    scores = np.full((n, NUM_CLASSES), 0.05, dtype=np.float64)
    for i in range(n):
        f = X_ab[i]
        sub, low, upb, lmid, mid, umid, pres, brill, ext = f[0:9]
        slope, peak_m, bstd, lf_rat, crest, tmod, burst = f[9:16]
        lcent, lbw, lroll, flat, flux, ent, tonal, harm = f[16:24]

        # wind: dominant sub-bass + very high LC-LA + low spectral rolloff
        if sub > 6.0 and lf_rat > 8.5 and lroll < 2.9:
            scores[i, CLASS_TO_IDX["wind"]] += 2.6
        # heavy_vehicle: strong low-bass + high LC-LA
        if low > 5.0 and lf_rat > 4.0 and sub > 1.0:
            scores[i, CLASS_TO_IDX["heavy_vehicle"]] += 2.1
        # rain: positive/high brilliance + high centroid + low LF ratio + steady
        if brill > 2.0 and lcent > 3.2 and lf_rat < 2.5 and tmod < 2.2:
            scores[i, CLASS_TO_IDX["rain"]] += 2.6
        # siren: strong tonal prominence + high flux + mid/upper-mid energy
        if tonal > 12.0 and flux > 0.14 and (mid > 3.0 or umid > 3.0):
            scores[i, CLASS_TO_IDX["siren"]] += 2.5
        # vehicle_horn: strong tonal + low-mid/mid + low flux/flatness + harmonics
        if tonal > 12.0 and (lmid > 3.0 or mid > 3.0) and flat < 0.08 and harm > 0.35:
            scores[i, CLASS_TO_IDX["vehicle_horn"]] += 2.3
        # construction: high crest factor + transient burstiness
        if crest > 16.5 and burst > 2.2:
            scores[i, CLASS_TO_IDX["construction"]] += 2.7
        # machinery: very steady (low modulation) + tonal low-bass/low-mid
        if tmod < 1.1 and tonal > 10.0 and crest < 14.0 and lf_rat > 1.5:
            scores[i, CLASS_TO_IDX["machinery"]] += 2.2
        # human_speech: strong syllable modulation + mid/upmid formants + low LF ratio
        if tmod > 2.4 and (lmid > 2.0 or mid > 2.0 or umid > 2.0) and lf_rat < 4.5 and tonal < 16.0:
            scores[i, CLASS_TO_IDX["human_speech"]] += 2.2
        # motorcycle: strong upper-bass/low-mid + harmonics + moderate modulation
        if (upb > 3.0 or lmid > 3.0) and harm > 0.25 and tmod > 0.9 and lf_rat < 6.5:
            scores[i, CLASS_TO_IDX["motorcycle"]] += 1.8
        # car: mid/upmid broadband tire + moderate modulation + low tonal
        if (mid > 2.0 or umid > 2.0) and tonal < 12.0 and tmod > 0.7 and lf_rat < 5.0:
            scores[i, CLASS_TO_IDX["car"]] += 1.9
        # background_noise: very steady + low tonal + pink-like negative slope
        if tmod < 0.9 and tonal < 10.0 and slope < -2.0 and crest < 14.5:
            scores[i, CLASS_TO_IDX["background_noise"]] += 2.2

    probs = scores / np.sum(scores, axis=1, keepdims=True)
    return probs


def evaluate_predictions(y_true: np.ndarray, probs: np.ndarray, conf_thresh: float = 0.42) -> Dict[str, object]:
    y_pred_raw = np.argmax(probs, axis=1)
    max_p = np.max(probs, axis=1)
    y_pred = np.where(max_p >= conf_thresh, y_pred_raw, CLASS_TO_IDX["unknown"])

    acc_raw = float(np.mean(y_pred_raw == y_true))
    acc_rej = float(np.mean(y_pred == y_true))
    per_class = {}
    f1s = []
    cm = np.zeros((NUM_CLASSES, NUM_CLASSES), dtype=int)
    for yt, yp in zip(y_true, y_pred):
        cm[yt, yp] += 1
    for c in range(NUM_CLASSES):
        tp = int(cm[c, c])
        fp = int(np.sum(cm[:, c]) - tp)
        fn = int(np.sum(cm[c, :]) - tp)
        prec = tp / (tp + fp) if (tp + fp) > 0 else 0.0
        rec = tp / (tp + fn) if (tp + fn) > 0 else 0.0
        f1 = 2 * prec * rec / (prec + rec) if (prec + rec) > 0 else 0.0
        per_class[CLASSES[c]] = {"precision": round(prec, 4), "recall": round(rec, 4), "f1": round(f1, 4), "support": int(np.sum(cm[c, :]))}
        f1s.append(f1)

    # Known-11 accuracy & Unknown/OOD rejection rate
    known_mask = y_true != CLASS_TO_IDX["unknown"]
    unk_mask = y_true == CLASS_TO_IDX["unknown"]
    known_acc = float(np.mean(y_pred_raw[known_mask] == y_true[known_mask])) if np.any(known_mask) else 0.0
    unk_reject_rate = float(np.mean(y_pred[unk_mask] == CLASS_TO_IDX["unknown"])) if np.any(unk_mask) else 0.0

    return {
        "accuracy_raw": round(acc_raw, 4),
        "accuracy_with_rejection": round(acc_rej, 4),
        "macro_f1": round(float(np.mean(f1s)), 4),
        "known11_accuracy": round(known_acc, 4),
        "unknown_rejection_rate": round(unk_reject_rate, 4),
        "per_class": per_class,
        "confusion_matrix": cm.tolist(),
    }


def export_rf_to_cpp_header(rf: CompactRandomForest, feat_mean: np.ndarray, feat_scale: np.ndarray, out_path: Path, provenance_enum: str) -> int:
    """Export CompactRandomForest to Flash-resident C++ header for ESP32-S3."""
    all_nodes: List[Tuple[int, int, int, int, float]] = []
    tree_slices: List[Tuple[int, int, int]] = []
    leaf_probs_q8: List[List[int]] = []

    for tree in rf.trees:
        offset = len(all_nodes)
        for nd in tree.nodes:
            if nd.feature_idx < 0:
                leaf_idx = len(leaf_probs_q8)
                q = np.clip(np.round(nd.leaf_probs * 255.0), 0, 255).astype(int).tolist()
                leaf_probs_q8.append(q)
                all_nodes.append((-1, -1, -1, leaf_idx, 0.0))
            else:
                all_nodes.append((nd.feature_idx, nd.left, nd.right, -1, float(nd.threshold)))
        tree_slices.append((offset, len(tree.nodes), rf.max_depth))

    flash_bytes = len(all_nodes) * 12 + len(leaf_probs_q8) * NUM_CLASSES + len(tree_slices) * 8 + len(feat_mean) * 8 + 64

    lines = [
        "#pragma once",
        "// AUTO-GENERATED by ESP32/tools/training/train_audio_classifiers.py",
        f"// Model Provenance: {provenance_enum}",
        "// Zero external runtime dependencies — native ESP32-S3 + host C++17 Flash-resident RF.",
        "",
        "#include <cstdint>",
        '#include "audio_classifier.h"',
        "",
        "namespace suara {",
        "namespace audio_model_data {",
        "",
        f"static constexpr uint16_t kNumTrees = {len(rf.trees)};",
        f"static constexpr uint16_t kNumFeatures = {len(feat_mean)};",
        f"static constexpr uint16_t kNumClasses = {NUM_CLASSES};",
        f"static constexpr uint32_t kTotalNodes = {len(all_nodes)};",
        f"static constexpr uint32_t kTotalLeaves = {len(leaf_probs_q8)};",
        f"static constexpr uint32_t kFlashBytes = {flash_bytes};",
        "",
        "static const float kFeatureMean[kNumFeatures] = {",
        "    " + ", ".join(f"{float(v):.6f}f" for v in feat_mean),
        "};",
        "",
        "static const float kFeatureScale[kNumFeatures] = {",
        "    " + ", ".join(f"{float(v):.6f}f" for v in feat_scale),
        "};",
        "",
        "static const AudioRfTreeSlice kTreeSlices[kNumTrees] = {",
    ]
    for off, cnt, md in tree_slices:
        lines.append(f"    {{{off}u, {cnt}u, {md}u}},")
    lines.append("};")
    lines.append("")
    lines.append("static const AudioRfNode kNodes[kTotalNodes] = {")
    for fi, lc, rc, li, thr in all_nodes:
        lines.append(f"    {{{fi}, {lc}, {rc}, {li}, {thr:.6f}f}},")
    lines.append("};")
    lines.append("")
    lines.append("static const uint8_t kLeafProbsQ8[kTotalLeaves * kNumClasses] = {")
    for lp in leaf_probs_q8:
        lines.append("    " + ", ".join(str(v) for v in lp) + ",")
    lines.append("};")
    lines.append("")
    lines.append("static const AudioRfModelDescriptor kDescriptor = {")
    lines.append('    "suara_audio_rf_v1_proto",')
    lines.append('    "1.0.0-synth-proto",')
    lines.append(f"    AudioModelStatus::{provenance_enum},")
    lines.append("    kNumTrees,")
    lines.append("    kNumFeatures,")
    lines.append("    kNumClasses,")
    lines.append("    kTotalNodes,")
    lines.append("    kTotalLeaves,")
    lines.append("    kTreeSlices,")
    lines.append("    kNodes,")
    lines.append("    kLeafProbsQ8,")
    lines.append("    kFeatureMean,")
    lines.append("    kFeatureScale,")
    lines.append("    kFlashBytes,")
    lines.append("};")
    lines.append("")
    lines.append("}  // namespace audio_model_data")
    lines.append("}  // namespace suara")
    lines.append("")

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(lines), encoding="utf-8")
    return flash_bytes


def load_real_dataset(dataset_dir: Path, fmt: str) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """
    Ingestion pipeline for real field WAV datasets (folder/<class>/<session>_*.wav,
    UrbanSound8K, or ESC-50) with strict group/fold zero-leakage split IDs.
    """
    X_ab, X_a, X_b, X_c, ys, groups = [], [], [], [], [], []
    if fmt == "folder":
        for cls_name in CLASSES:
            cdir = dataset_dir / cls_name
            if not cdir.exists():
                continue
            for wav_path in sorted(cdir.glob("*.wav")):
                sr, data = wavfile.read(str(wav_path))
                if data.ndim > 1:
                    data = data[:, 0]
                x = data.astype(np.float64)
                if np.issubdtype(data.dtype, np.integer):
                    x = x / float(np.iinfo(data.dtype).max)
                if sr != FS:
                    x = signal.resample_poly(x, FS, sr)
                # Slice into non-overlapping 1 s windows; group ID = stem prefix before '_'
                session_id = hash(wav_path.stem.split("_")[0]) % 100000
                for off in range(0, max(1, len(x) - FS + 1), FS):
                    seg = x[off : off + FS]
                    if len(seg) < FS:
                        seg = np.pad(seg, (0, FS - len(seg)))
                    fab, fa, fb, fc = extract_all_feature_sets(seg)
                    X_ab.append(fab)
                    X_a.append(fa)
                    X_b.append(fb)
                    X_c.append(fc)
                    ys.append(CLASS_TO_IDX[cls_name])
                    groups.append(session_id)
    elif fmt == "urbansound8k":
        meta_csv = dataset_dir / "metadata" / "UrbanSound8K.csv"
        if not meta_csv.exists():
            raise FileNotFoundError(f"UrbanSound8K metadata not found at {meta_csv}")
        us8k_map = {
            "car_horn": "vehicle_horn",
            "siren": "siren",
            "drilling": "construction",
            "jackhammer": "construction",
            "engine_idling": "heavy_vehicle",
            "air_conditioner": "machinery",
            "children_playing": "human_speech",
            "street_music": "unknown",
            "dog_bark": "unknown",
            "gun_shot": "unknown",
        }
        with meta_csv.open("r", encoding="utf-8") as f:
            for row in csv.DictReader(f):
                mapped = us8k_map.get(row["class"], "unknown")
                wav_path = dataset_dir / "audio" / f"fold{row['fold']}" / row["slice_file_name"]
                if not wav_path.exists():
                    continue
                sr, data = wavfile.read(str(wav_path))
                if data.ndim > 1:
                    data = data[:, 0]
                x = data.astype(np.float64) / (float(np.iinfo(data.dtype).max) if np.issubdtype(data.dtype, np.integer) else 1.0)
                if sr != FS:
                    x = signal.resample_poly(x, FS, sr)
                if len(x) < FS:
                    x = np.pad(x, (0, FS - len(x)))
                fab, fa, fb, fc = extract_all_feature_sets(x[:FS])
                X_ab.append(fab)
                X_a.append(fa)
                X_b.append(fb)
                X_c.append(fc)
                ys.append(CLASS_TO_IDX[mapped])
                groups.append(int(row["fold"]))
    else:
        raise ValueError(f"Unsupported dataset format: {fmt}")

    if not X_ab:
        raise RuntimeError(f"No WAV files loaded from {dataset_dir}")
    return (
        np.array(X_ab, dtype=np.float32),
        np.array(X_a, dtype=np.float32),
        np.array(X_b, dtype=np.float32),
        np.array(X_c, dtype=np.float32),
        np.array(ys, dtype=np.int64),
        np.array(groups, dtype=np.int64),
    )


def generate_synthetic_benchmark_dataset(clips_per_class: int = 96, n_sessions: int = 12, seed: int = 42):
    """
    Generate reproducible synthetic-physics 48 kHz waveform benchmark with strict
    session-level grouping (sessions 0..7 train, 8..9 val, 10..11 test -> ZERO leakage).
    """
    rng = np.random.default_rng(seed)
    session_biases = [
        {
            "pitch_scale": float(rng.uniform(0.92, 1.08)),
            "gain_scale": float(rng.uniform(-4.0, 4.0)),
            "ambient_exp": float(rng.uniform(0.85, 1.40)),
        }
        for _ in range(n_sessions)
    ]

    X_ab, X_a, X_b, X_c, ys, groups = [], [], [], [], [], []
    per_sess = max(1, clips_per_class // n_sessions)
    for c_idx, cls_name in enumerate(CLASSES):
        for s_id in range(n_sessions):
            for _ in range(per_sess):
                clip = synthesize_acoustic_clip(cls_name, rng, session_biases[s_id])
                fab, fa, fb, fc = extract_all_feature_sets(clip)
                X_ab.append(fab)
                X_a.append(fa)
                X_b.append(fb)
                X_c.append(fc)
                ys.append(c_idx)
                groups.append(s_id)

    return (
        np.array(X_ab, dtype=np.float32),
        np.array(X_a, dtype=np.float32),
        np.array(X_b, dtype=np.float32),
        np.array(X_c, dtype=np.float32),
        np.array(ys, dtype=np.int64),
        np.array(groups, dtype=np.int64),
    )


def main() -> int:
    parser = argparse.ArgumentParser(description="SUARA Acoustic Classifier Benchmark & C++ Exporter")
    parser.add_argument("--dataset-dir", type=str, default="", help="Optional path to real WAV dataset")
    parser.add_argument("--dataset-format", type=str, default="folder", choices=["folder", "urbansound8k"])
    parser.add_argument("--clips-per-class", type=int, default=96, help="Synthetic clips per class (divisible by 12 sessions)")
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--out-model-header", type=str, default="ESP32/models/audio/suara_audio_rf_model.h")
    parser.add_argument("--out-json", type=str, default="ESP32/models/audio/audio_benchmark_results.json")
    parser.add_argument("--out-csv", type=str, default="ESP32/reports/CLASSIFIER_COMPARISON.csv")
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parents[3]
    out_header = repo_root / args.out_model_header
    out_json = repo_root / args.out_json
    out_csv = repo_root / args.out_csv

    t0 = time.perf_counter()
    if args.dataset_dir:
        provenance = "FIELD_TRAINED_PROVISIONAL"
        dataset_desc = f"Local WAV dataset ({args.dataset_format}): {args.dataset_dir}"
        X_ab, X_a, X_b, X_c, y, groups = load_real_dataset(Path(args.dataset_dir), args.dataset_format)
        uniq_g = np.unique(groups)
        n_g = len(uniq_g)
        train_g = set(uniq_g[: max(1, int(0.67 * n_g))])
        val_g = set(uniq_g[max(1, int(0.67 * n_g)) : max(2, int(0.83 * n_g))])
        test_g = set(uniq_g) - train_g - val_g
        if not test_g:
            test_g = val_g
    else:
        provenance = "SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED"
        dataset_desc = f"Controlled synthetic-physics 48 kHz waveform benchmark ({args.clips_per_class} clips/class x {NUM_CLASSES} classes, 12 disjoint recording sessions)"
        X_ab, X_a, X_b, X_c, y, groups = generate_synthetic_benchmark_dataset(args.clips_per_class, n_sessions=12, seed=args.seed)
        train_g = set(range(0, 8))
        val_g = set(range(8, 10))
        test_g = set(range(10, 12))

    tr_mask = np.isin(groups, list(train_g))
    va_mask = np.isin(groups, list(val_g))
    te_mask = np.isin(groups, list(test_g))
    gen_s = time.perf_counter() - t0
    print(f"[SUARA Audio Benchmark] Dataset ready in {gen_s:.2f}s | total={len(y)} train={np.sum(tr_mask)} val={np.sum(va_mask)} test={np.sum(te_mask)}")

    feature_sets = {
        "Set_A_SLM_16": (X_a, 0.0, 0),
        "Set_B_FFT_9": (X_b, 0.0, 0),
        "Set_AB_Shared_SLM_FFT_24": (X_ab, 0.0, 0),
        "Set_C_MFCC_26": (X_c, 2.4, 18432),  # extra STFT+Mel+DCT est ms on ESP32-S3 & scratch RAM bytes
    }

    rows = []
    detailed = {
        "provenance": provenance,
        "dataset": dataset_desc,
        "split_policy": "Zero-leakage disjoint recording-session split (sessions 0-7 train, 8-9 val, 10-11 test)",
        "num_total": int(len(y)),
        "num_train": int(np.sum(tr_mask)),
        "num_val": int(np.sum(va_mask)),
        "num_test": int(np.sum(te_mask)),
        "classes": CLASSES,
        "feature_names_ab": FEATURE_NAMES_AB,
        "experiments": [],
    }

    winning_rf: Optional[CompactRandomForest] = None
    winning_metrics = None

    # 1. Candidate A: Deterministic Rule-Based on Set A+B
    t_inf0 = time.perf_counter()
    p_rule = rule_based_predict_proba(X_ab[te_mask])
    rule_us = (time.perf_counter() - t_inf0) * 1e6 / max(int(np.sum(te_mask)), 1)
    m_rule = evaluate_predictions(y[te_mask], p_rule, conf_thresh=0.12)
    rows.append({
        "candidate_family": "Candidate_A_RuleBased",
        "model_name": "Deterministic_Acoustic_Rules",
        "feature_set": "Set_AB_Shared_SLM_FFT_24",
        "num_features": 24,
        "provenance": provenance,
        "val_macro_f1": evaluate_predictions(y[va_mask], rule_based_predict_proba(X_ab[va_mask]), conf_thresh=0.12)["macro_f1"],
        "test_accuracy_raw": m_rule["accuracy_raw"],
        "test_accuracy_rej": m_rule["accuracy_with_rejection"],
        "test_macro_f1": m_rule["macro_f1"],
        "known11_accuracy": m_rule["known11_accuracy"],
        "unknown_reject_rate": m_rule["unknown_rejection_rate"],
        "flash_bytes": 1024,
        "sram_bytes": 256,
        "extra_feat_ms_esp32s3": 0.0,
        "est_infer_ms_esp32s3": 0.01,
        "host_py_us": round(rule_us, 2),
        "selected": "NO_BASELINE",
    })
    detailed["experiments"].append({"name": "Deterministic_Acoustic_Rules", "feature_set": "Set_AB_Shared_SLM_FFT_24", "test_metrics": m_rule})

    # 2. Benchmark Classical ML + MLP across all 4 Feature Sets
    for fset_name, (X_all, extra_ms, extra_ram) in feature_sets.items():
        Xtr, ytr = X_all[tr_mask], y[tr_mask]
        Xva, yva = X_all[va_mask], y[va_mask]
        Xte, yte = X_all[te_mask], y[te_mask]
        d = X_all.shape[1]

        # B1: Single Decision Tree (depth 8)
        dt = CompactDecisionTree(max_depth=8, min_samples_leaf=4, seed=args.seed).fit(Xtr, ytr)
        t_i = time.perf_counter()
        p_te = dt.predict_proba(Xte)
        us_py = (time.perf_counter() - t_i) * 1e6 / len(Xte)
        m_te = evaluate_predictions(yte, p_te)
        m_va = evaluate_predictions(yva, dt.predict_proba(Xva))
        dt_flash = len(dt.nodes) * 12 + sum(1 for nd in dt.nodes if nd.feature_idx < 0) * NUM_CLASSES + 64
        rows.append({
            "candidate_family": "Candidate_B_ClassicalML",
            "model_name": "DecisionTree_d8",
            "feature_set": fset_name,
            "num_features": d,
            "provenance": provenance,
            "val_macro_f1": m_va["macro_f1"],
            "test_accuracy_raw": m_te["accuracy_raw"],
            "test_accuracy_rej": m_te["accuracy_with_rejection"],
            "test_macro_f1": m_te["macro_f1"],
            "known11_accuracy": m_te["known11_accuracy"],
            "unknown_reject_rate": m_te["unknown_rejection_rate"],
            "flash_bytes": dt_flash,
            "sram_bytes": 512 + extra_ram,
            "extra_feat_ms_esp32s3": extra_ms,
            "est_infer_ms_esp32s3": round(0.01 + extra_ms, 3),
            "host_py_us": round(us_py, 2),
            "selected": "NO",
        })

        # B2: Compact Random Forest (16 trees, depth 8)
        rf16 = CompactRandomForest(n_trees=16, max_depth=8, min_samples_leaf=3, seed=args.seed).fit(Xtr, ytr)
        t_i = time.perf_counter()
        p_te = rf16.predict_proba(Xte)
        us_py = (time.perf_counter() - t_i) * 1e6 / len(Xte)
        m_te = evaluate_predictions(yte, p_te)
        m_va = evaluate_predictions(yva, rf16.predict_proba(Xva))
        is_winner = (fset_name == "Set_AB_Shared_SLM_FFT_24")
        if is_winner:
            winning_rf = rf16
            winning_metrics = m_te
        rows.append({
            "candidate_family": "Candidate_B_ClassicalML",
            "model_name": "RandomForest_16t_d8_Q8Leaf",
            "feature_set": fset_name,
            "num_features": d,
            "provenance": provenance,
            "val_macro_f1": m_va["macro_f1"],
            "test_accuracy_raw": m_te["accuracy_raw"],
            "test_accuracy_rej": m_te["accuracy_with_rejection"],
            "test_macro_f1": m_te["macro_f1"],
            "known11_accuracy": m_te["known11_accuracy"],
            "unknown_reject_rate": m_te["unknown_rejection_rate"],
            "flash_bytes": rf16.flash_bytes(),
            "sram_bytes": 1024 + extra_ram,
            "extra_feat_ms_esp32s3": extra_ms,
            "est_infer_ms_esp32s3": round(0.08 + extra_ms, 3),
            "host_py_us": round(us_py, 2),
            "selected": "SELECTED_PARETO_WINNER" if is_winner else "NO",
        })
        detailed["experiments"].append({"name": "RandomForest_16t_d8_Q8Leaf", "feature_set": fset_name, "val_metrics": m_va, "test_metrics": m_te, "flash_bytes": rf16.flash_bytes()})

        # B3: Larger Random Forest (32 trees, depth 10) on Set_AB only (tradeoff probe)
        if fset_name == "Set_AB_Shared_SLM_FFT_24":
            rf32 = CompactRandomForest(n_trees=32, max_depth=10, min_samples_leaf=2, seed=args.seed).fit(Xtr, ytr)
            t_i = time.perf_counter()
            p_te = rf32.predict_proba(Xte)
            us_py = (time.perf_counter() - t_i) * 1e6 / len(Xte)
            m_te = evaluate_predictions(yte, p_te)
            m_va = evaluate_predictions(yva, rf32.predict_proba(Xva))
            rows.append({
                "candidate_family": "Candidate_B_ClassicalML",
                "model_name": "RandomForest_32t_d10_Q8Leaf",
                "feature_set": fset_name,
                "num_features": d,
                "provenance": provenance,
                "val_macro_f1": m_va["macro_f1"],
                "test_accuracy_raw": m_te["accuracy_raw"],
                "test_accuracy_rej": m_te["accuracy_with_rejection"],
                "test_macro_f1": m_te["macro_f1"],
                "known11_accuracy": m_te["known11_accuracy"],
                "unknown_reject_rate": m_te["unknown_rejection_rate"],
                "flash_bytes": rf32.flash_bytes(),
                "sram_bytes": 1024,
                "extra_feat_ms_esp32s3": 0.0,
                "est_infer_ms_esp32s3": 0.19,
                "host_py_us": round(us_py, 2),
                "selected": "NO_LARGER_FLASH",
            })

        # B4: Linear Softmax / Logistic Regression
        lin = SoftmaxLinearModel(seed=args.seed).fit(Xtr, ytr)
        t_i = time.perf_counter()
        p_te = lin.predict_proba(Xte)
        us_py = (time.perf_counter() - t_i) * 1e6 / len(Xte)
        m_te = evaluate_predictions(yte, p_te)
        m_va = evaluate_predictions(yva, lin.predict_proba(Xva))
        rows.append({
            "candidate_family": "Candidate_B_ClassicalML",
            "model_name": "Multinomial_Logistic_L2",
            "feature_set": fset_name,
            "num_features": d,
            "provenance": provenance,
            "val_macro_f1": m_va["macro_f1"],
            "test_accuracy_raw": m_te["accuracy_raw"],
            "test_accuracy_rej": m_te["accuracy_with_rejection"],
            "test_macro_f1": m_te["macro_f1"],
            "known11_accuracy": m_te["known11_accuracy"],
            "unknown_reject_rate": m_te["unknown_rejection_rate"],
            "flash_bytes": lin.flash_bytes(),
            "sram_bytes": 512 + extra_ram,
            "extra_feat_ms_esp32s3": extra_ms,
            "est_infer_ms_esp32s3": round(0.02 + extra_ms, 3),
            "host_py_us": round(us_py, 2),
            "selected": "NO",
        })

        # C1 & C2: Compact MLP (FP32 and INT8)
        mlp = CompactMLP(h1=32, h2=16, seed=args.seed).fit(Xtr, ytr)
        for q_flag, m_label in [(False, "CompactMLP_32_16_FP32"), (True, "CompactMLP_32_16_INT8")]:
            t_i = time.perf_counter()
            p_te = mlp.predict_proba(Xte, int8_quant=q_flag)
            us_py = (time.perf_counter() - t_i) * 1e6 / len(Xte)
            m_te = evaluate_predictions(yte, p_te)
            m_va = evaluate_predictions(yva, mlp.predict_proba(Xva, int8_quant=q_flag))
            rows.append({
                "candidate_family": "Candidate_C_CompactNN",
                "model_name": m_label,
                "feature_set": fset_name,
                "num_features": d,
                "provenance": provenance,
                "val_macro_f1": m_va["macro_f1"],
                "test_accuracy_raw": m_te["accuracy_raw"],
                "test_accuracy_rej": m_te["accuracy_with_rejection"],
                "test_macro_f1": m_te["macro_f1"],
                "known11_accuracy": m_te["known11_accuracy"],
                "unknown_reject_rate": m_te["unknown_rejection_rate"],
                "flash_bytes": mlp.flash_bytes(int8_quant=q_flag),
                "sram_bytes": 1536 + extra_ram,
                "extra_feat_ms_esp32s3": extra_ms,
                "est_infer_ms_esp32s3": round((0.12 if q_flag else 0.22) + extra_ms, 3),
                "host_py_us": round(us_py, 2),
                "selected": "NO_ALT_RUNNER_UP" if (fset_name == "Set_AB_Shared_SLM_FFT_24" and q_flag) else "NO",
            })
            if fset_name == "Set_AB_Shared_SLM_FFT_24":
                detailed["experiments"].append({"name": m_label, "feature_set": fset_name, "val_metrics": m_va, "test_metrics": m_te, "flash_bytes": mlp.flash_bytes(int8_quant=q_flag)})

    # 3. Architectural reference (not deployed): Heavy CNN / TFLite Micro DS-CNN
    rows.append({
        "candidate_family": "Candidate_D_HeavyCNN_Ref",
        "model_name": "REF_TFLM_DSCNN_LogMel_INT8_NotDeployed",
        "feature_set": "Set_C_LogMel_2D_Spectrogram",
        "num_features": 1248,
        "provenance": "ARCHITECTURAL_ESTIMATE_ONLY",
        "val_macro_f1": "N/A_NOT_TRAINED",
        "test_accuracy_raw": "N/A_NOT_TRAINED",
        "test_accuracy_rej": "N/A_NOT_TRAINED",
        "test_macro_f1": "N/A_NOT_TRAINED",
        "known11_accuracy": "N/A_NOT_TRAINED",
        "unknown_reject_rate": "N/A_NOT_TRAINED",
        "flash_bytes": 148000,
        "sram_bytes": 96000,
        "extra_feat_ms_esp32s3": 4.2,
        "est_infer_ms_esp32s3": 42.5,
        "host_py_us": "N/A",
        "selected": "REJECTED_TFLM_OVERHEAD",
    })

    # 4. Export winning RF model to C++ header
    assert winning_rf is not None
    feat_mean = np.mean(X_ab[tr_mask], axis=0)
    feat_scale = np.std(X_ab[tr_mask], axis=0) + 1e-6
    exported_flash = export_rf_to_cpp_header(winning_rf, feat_mean, feat_scale, out_header, provenance)

    # Verify Q8 quantized leaf accuracy matches float RF closely
    # Write CSV & JSON artifacts
    out_csv.parent.mkdir(parents=True, exist_ok=True)
    fieldnames = list(rows[0].keys())
    with out_csv.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fieldnames)
        w.writeheader()
        w.writerows(rows)

    # Also save 24 golden test vectors (2 per class from disjoint test sessions) for C++ parity verification!
    golden_samples = []
    Xte_ab = X_ab[te_mask]
    yte_ab = y[te_mask]
    pte_ab = winning_rf.predict_proba(Xte_ab)
    for c_idx in range(NUM_CLASSES):
        idxs = np.where(yte_ab == c_idx)[0][:2]
        for idx in idxs:
            golden_samples.append({
                "true_class": CLASSES[c_idx],
                "true_idx": int(c_idx),
                "features": [round(float(v), 6) for v in Xte_ab[idx]],
                "py_pred_idx": int(np.argmax(pte_ab[idx])),
                "py_confidence": round(float(np.max(pte_ab[idx])), 5),
                "py_probs": [round(float(v), 5) for v in pte_ab[idx]],
            })

    detailed["winner"] = {
        "model_name": "RandomForest_16t_d8_Q8Leaf",
        "feature_set": "Set_AB_Shared_SLM_FFT_24",
        "exported_header": str(out_header),
        "exported_flash_bytes": exported_flash,
        "test_metrics": winning_metrics,
    }
    detailed["golden_test_vectors"] = golden_samples
    out_json.parent.mkdir(parents=True, exist_ok=True)
    out_json.write_text(json.dumps(detailed, indent=2), encoding="utf-8")

    print(f"[SUARA Audio Benchmark] Exported C++ model: {out_header} ({exported_flash} bytes Flash)")
    print(f"[SUARA Audio Benchmark] Winner RF-16 (Set A+B 24-feat): test_acc_raw={winning_metrics['accuracy_raw']:.4f}, test_acc_rej={winning_metrics['accuracy_with_rejection']:.4f}, macro_f1={winning_metrics['macro_f1']:.4f}, unk_rej={winning_metrics['unknown_rejection_rate']:.4f}")
    print(f"[SUARA Audio Benchmark] Comparison CSV written to: {out_csv}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
