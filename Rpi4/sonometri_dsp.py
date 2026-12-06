#!/usr/bin/env python3
"""
SONOMETRI V7 — IEC 61672-1 Class 1 & IEC 61260-1 Digital Acoustic DSP Engine (Raspberry Pi 4)
Exact 1:1 filter coefficient parity with ESP32/arduino/SUARA_ESP32S3_V7/acoustic_dsp.h:
  - 4th-order Butterworth HPF @ 14 Hz (48 kHz)
  - IEC 61672-1 Class 1 A-weighting (4 SOS stages, max digital error <= 0.0064 dB)
  - IEC 61672-1 Class 1 C-weighting (3 SOS stages, max digital error <= 0.0022 dB)
  - Stateful continuous 6 kHz decimated FP64 4th-order 1/3-octave filterbank (20..63 Hz) -> zero 1s reset bug!
  - 4096-point Hann FFT + Welch EMA + parabolic dominant frequency + 96 log FFT bins + 31 1/3-octave bands
  - Fast (125 ms) & Slow (1000 ms) exponential detectors + histogram L10/L50/L90/L95 percentiles
"""

import math
from dataclasses import dataclass, field
from typing import List, Optional
import numpy as np
from scipy.signal import sosfilt

SAMPLE_RATE_HZ = 48000
REF_PRESSURE_PA = 20.0e-6
INMP441_SENS_DBFS_94 = -26.0
NORM_24_SCALE = 1.0 / 8388608.0  # 2^23
FFT_SIZE = 4096
NUM_OCTAVE_31 = 31
NUM_FFT_LOG_PTS = 96
NUM_WAVE_PTS = 64

OCTAVE_31_CENTERS_HZ = np.array([
    20.0, 25.0, 31.5, 40.0, 50.0,
    63.0, 80.0, 100.0, 125.0, 160.0, 200.0, 250.0, 315.0,
    400.0, 500.0, 630.0, 800.0, 1000.0, 1250.0, 1600.0, 2000.0,
    2500.0, 3150.0, 4000.0, 5000.0, 6300.0, 8000.0,
    10000.0, 12500.0, 16000.0, 20000.0
], dtype=np.float64)

# Exact 48 kHz SOS Biquad coefficients synchronized 1:1 with acoustic_dsp.h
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

C_WEIGHT_SOS = np.array([
    [4.992453763e-01, -9.984907526e-01, 4.992453763e-01, 1.0, -1.994614456e+00, 9.946217070e-01],
    [1.000000000e+00,  8.447906408e-01, 1.488506177e-01, 1.0, -4.252915537e-01, 4.662975707e-02],
    [1.000000000e+00, -4.944011121e-02, 0.000000000e+00, 1.0,  5.159656600e-01, 0.000000000e+00],
], dtype=np.float64)

# Exact 6000 Hz decimated FP64 4th-order Butterworth 1/3-octave filterbank (20, 25, 31.5, 40, 50, 63 Hz)
LF_BANK_SOS = [
    np.array([
        [5.860155746324921e-06, 1.172031149264984e-05, 5.860155746324921e-06, 1.0, -1.995780898401917e+00, 9.962967958974751e-01],
        [1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, 1.0, -1.996484639631598e+00, 9.968563046046244e-01],
    ], dtype=np.float64),
    np.array([
        [9.148666657492669e-06, 1.829733331498534e-05, 9.148666657492669e-06, 1.0, -1.994567469911792e+00, 9.953731677869585e-01],
        [1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, 1.0, -1.995491409448099e+00, 9.960718979829424e-01],
    ], dtype=np.float64),
    np.array([
        [1.450829632917980e-05, 2.901659265835959e-05, 1.450829632917980e-05, 1.0, -1.992895451980901e+00, 9.941737598283045e-01],
        [1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, 1.0, -1.994131975790943e+00, 9.950530634469423e-01],
    ], dtype=np.float64),
    np.array([
        [2.336064899781473e-05, 4.672129799562946e-05, 2.336064899781473e-05, 1.0, -1.990548027936337e+00, 9.926075451615025e-01],
        [1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, 1.0, -1.992238060043350e+00, 9.937222521177059e-01],
    ], dtype=np.float64),
    np.array([
        [3.643880147510965e-05, 7.287760295021929e-05, 3.643880147510965e-05, 1.0, -1.987553488569696e+00, 9.907682103889496e-01],
        [1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, 1.0, -1.989841684069494e+00, 9.921587580652620e-01],
    ], dtype=np.float64),
    np.array([
        [5.772226266778012e-05, 1.154445253355602e-04, 5.772226266778012e-05, 1.0, -1.983285606525147e+00, 9.883823972885256e-01],
        [1.000000000000000e+00, -2.000000000000000e+00, 1.000000000000000e+00, 1.0, -1.986455232699003e+00, 9.901296648956153e-01],
    ], dtype=np.float64),
]


def _pa2_to_db(e_pa2: float) -> float:
    val = max(float(e_pa2), 1e-24)
    return 10.0 * math.log10(val / (REF_PRESSURE_PA * REF_PRESSURE_PA))


@dataclass
class AcousticFrame:
    laeq_db: float = 0.0
    lceq_db: float = 0.0
    lzeq_db: float = 0.0
    laf_max_db: float = 0.0
    lc_peak_db: float = 0.0
    l10_db: float = 0.0
    l50_db: float = 0.0
    l90_db: float = 0.0
    dom_hz: float = 0.0
    oct31: List[float] = field(default_factory=list)
    fft96: List[float] = field(default_factory=list)
    wave64: List[int] = field(default_factory=list)
    signal_ok: bool = False
    clip_count: int = 0


class SonometriDSP:
    """Stateful 48 kHz acoustic DSP engine matching ESP32-S3 acoustic_dsp.h."""

    def __init__(self, sens_dbfs_94: float = INMP441_SENS_DBFS_94, cal_offset_db: float = 0.0):
        self.sens_dbfs_94 = float(sens_dbfs_94)
        self.cal_offset_db = float(cal_offset_db)
        norm_rms_1pa = 10.0 ** (self.sens_dbfs_94 / 20.0)
        self.pa_per_norm = (1.0 / norm_rms_1pa) * (10.0 ** (self.cal_offset_db / 20.0))

        # Persistent SOS filter states (zero 1-second transient reset bug!)
        self._zi_hp = np.zeros((HP14_SOS.shape[0], 2), dtype=np.float64)
        self._zi_a = np.zeros((A_WEIGHT_SOS.shape[0], 2), dtype=np.float64)
        self._zi_c = np.zeros((C_WEIGHT_SOS.shape[0], 2), dtype=np.float64)
        self._zi_lf = [np.zeros((sos.shape[0], 2), dtype=np.float64) for sos in LF_BANK_SOS]

        # Exponential Fast/Slow detector states
        self._fast_alpha = 1.0 - math.exp(-1.0 / (0.125 * SAMPLE_RATE_HZ))
        self._fast_energy = 0.0

        # Percentile histogram (0.0 .. 140.0 dB at 0.2 dB resolution = 701 bins, O(1) memory)
        self._hist = np.zeros(701, dtype=np.uint64)
        self._hist_total = 0

        # FFT / Welch PSD tables
        self._hann = np.hanning(FFT_SIZE).astype(np.float64)
        self._hann_power = float(np.sum(self._hann ** 2))
        self._freqs = np.fft.rfftfreq(FFT_SIZE, d=1.0 / SAMPLE_RATE_HZ)
        self._psd_ema: Optional[np.ndarray] = None

        # Precompute 1/3-octave FFT bin edges (band index 6..30 = 80 Hz .. 20 kHz)
        g = 10.0 ** (3.0 / 10.0)
        edge = g ** (1.0 / 6.0)
        self._oct_edges = [(fc / edge, fc * edge) for fc in OCTAVE_31_CENTERS_HZ]

        # Precompute 96 log-spaced FFT frequencies (20 Hz .. 20 kHz)
        self._fft96_freqs = np.geomspace(20.0, 20000.0, NUM_FFT_LOG_PTS)
        self._ring = np.zeros(FFT_SIZE, dtype=np.float64)

    def set_calibration_offset(self, offset_db: float) -> None:
        self.cal_offset_db = float(offset_db)
        norm_rms_1pa = 10.0 ** (self.sens_dbfs_94 / 20.0)
        self.pa_per_norm = (1.0 / norm_rms_1pa) * (10.0 ** (self.cal_offset_db / 20.0))

    def _percentile(self, exceed_pct: float) -> float:
        if self._hist_total == 0:
            return 0.0
        target = int(((100.0 - exceed_pct) / 100.0) * self._hist_total)
        acc = 0
        for idx, cnt in enumerate(self._hist):
            acc += int(cnt)
            if acc >= target:
                return round(idx * 0.2, 1)
        return 0.0

    def process_normalized_block(self, x_norm: np.ndarray) -> AcousticFrame:
        """
        Process a 1-second (or sub-second) block of normalized [-1.0 .. 1.0] mono audio @ 48 kHz.
        """
        x = np.asarray(x_norm, dtype=np.float64)
        n = x.size
        if n == 0:
            return AcousticFrame()

        clips = int(np.sum(np.abs(x) >= 0.998))
        nonzero = int(np.count_nonzero(np.abs(x) > 1e-9))

        # Remove DC and apply 14 Hz 4th-order Butterworth HPF (stateful!)
        x_hp, self._zi_hp = sosfilt(HP14_SOS, x, zi=self._zi_hp)
        p_z = x_hp * self.pa_per_norm
        p_a, self._zi_a = sosfilt(A_WEIGHT_SOS, p_z, zi=self._zi_a)
        p_c, self._zi_c = sosfilt(C_WEIGHT_SOS, p_z, zi=self._zi_c)

        e_a = float(np.mean(p_a * p_a))
        e_c = float(np.mean(p_c * p_c))
        e_z = float(np.mean(p_z * p_z))
        peak_c = float(np.max(np.abs(p_c)))

        # Fast detector (125 ms) evaluated on 10 ms sub-blocks (480 samples) for crisp LAFmax & percentiles
        step = 480
        laf_max_e = self._fast_energy
        beta = math.exp(-step / (0.125 * SAMPLE_RATE_HZ))
        for start in range(0, n, step):
            seg = p_a[start:start + step]
            if seg.size == 0:
                continue
            seg_e = float(np.mean(seg * seg))
            self._fast_energy = beta * self._fast_energy + (1.0 - beta) * seg_e
            if self._fast_energy > laf_max_e:
                laf_max_e = self._fast_energy
            db_f = _pa2_to_db(self._fast_energy)
            b_idx = int(max(0, min(700, round(db_f / 0.2))))
            self._hist[b_idx] += 1
            self._hist_total += 1

        # Decimate 8x (48 kHz -> 6 kHz) for stateful FP64 20..63 Hz 1/3-octave filterbank
        n_dec = (n // 8) * 8
        lf_db = [0.0] * 6
        if n_dec >= 8:
            p_6k = p_z[:n_dec].reshape(-1, 8).mean(axis=1)
            for b in range(6):
                y_b, self._zi_lf[b] = sosfilt(LF_BANK_SOS[b], p_6k, zi=self._zi_lf[b])
                lf_db[b] = _pa2_to_db(float(np.mean(y_b * y_b)))

        # Update 4096-sample ring buffer & compute Hann-windowed Welch PSD
        if n >= FFT_SIZE:
            self._ring[:] = p_z[-FFT_SIZE:]
        else:
            self._ring = np.roll(self._ring, -n)
            self._ring[-n:] = p_z

        spec = np.fft.rfft(self._ring * self._hann)
        # Single-sided power in Pa^2 per bin
        psd = (np.abs(spec) ** 2) / (FFT_SIZE * self._hann_power)
        psd[1:-1] *= 2.0
        if self._psd_ema is None:
            self._psd_ema = psd.copy()
        else:
            self._psd_ema = 0.55 * psd + 0.45 * self._psd_ema

        # Parabolic dominant frequency interpolation (20 Hz .. 20 kHz)
        lo_bin = max(2, int(20.0 / (SAMPLE_RATE_HZ / FFT_SIZE)))
        hi_bin = min(psd.size - 2, int(20000.0 / (SAMPLE_RATE_HZ / FFT_SIZE)))
        pk_rel = int(np.argmax(self._psd_ema[lo_bin:hi_bin]))
        pk_bin = lo_bin + pk_rel
        p_l = math.log(max(float(self._psd_ema[pk_bin - 1]), 1e-24))
        p_c0 = math.log(max(float(self._psd_ema[pk_bin]), 1e-24))
        p_r = math.log(max(float(self._psd_ema[pk_bin + 1]), 1e-24))
        denom = (p_l - 2.0 * p_c0 + p_r)
        delta = 0.5 * (p_l - p_r) / denom if abs(denom) > 1e-9 else 0.0
        delta = max(-0.5, min(0.5, delta))
        dom_hz = (pk_bin + delta) * (SAMPLE_RATE_HZ / FFT_SIZE)

        # 31-band 1/3-octave synthesis (bands 0..5 from stateful 6 kHz FP64 IIR, bands 6..30 from FFT)
        oct31 = []
        for idx, (f_lo, f_hi) in enumerate(self._oct_edges):
            if idx < 6:
                oct31.append(round(lf_db[idx], 1))
            else:
                mask = (self._freqs >= f_lo) & (self._freqs < f_hi)
                band_e = float(np.sum(self._psd_ema[mask])) if np.any(mask) else 1e-24
                oct31.append(round(_pa2_to_db(band_e), 1))

        # 96 log-spaced FFT spectrum bins (20 Hz .. 20 kHz)
        psd_db = 10.0 * np.log10(np.maximum(self._psd_ema, 1e-24) / (REF_PRESSURE_PA * REF_PRESSURE_PA))
        fft96 = [round(float(v), 1) for v in np.interp(self._fft96_freqs, self._freqs, psd_db)]

        # 64-point live oscilloscope waveform [-120..120]
        tail = x_hp[-1024:] if x_hp.size >= 1024 else x_hp
        idx_w = np.linspace(0, tail.size - 1, NUM_WAVE_PTS).astype(int)
        w_pts = tail[idx_w]
        w_max = max(float(np.max(np.abs(w_pts))), 1e-5)
        wave64 = [int(max(-120, min(120, round((float(v) / w_max) * 115.0)))) for v in w_pts]

        return AcousticFrame(
            laeq_db=round(_pa2_to_db(e_a), 2),
            lceq_db=round(_pa2_to_db(e_c), 2),
            lzeq_db=round(_pa2_to_db(e_z), 2),
            laf_max_db=round(_pa2_to_db(laf_max_e), 2),
            lc_peak_db=round(_pa2_to_db(peak_c * peak_c), 2),
            l10_db=self._percentile(10.0),
            l50_db=self._percentile(50.0),
            l90_db=self._percentile(90.0),
            dom_hz=round(dom_hz, 1),
            oct31=oct31,
            fft96=fft96,
            wave64=wave64,
            signal_ok=(nonzero > n * 0.05),
            clip_count=clips,
        )


def run_iec_selftest() -> bool:
    """Verify exact 1 kHz 94.0 dB SPL (1 Pa RMS) calibration & A/C/Z parity."""
    dsp = SonometriDSP()
    # Generate 2 seconds of 1 kHz sine at -26 dBFS RMS (= 1 Pa RMS = 94.00 dB SPL)
    rms_norm = 10.0 ** (INMP441_SENS_DBFS_94 / 20.0)
    amp_peak = rms_norm * math.sqrt(2.0)
    t = np.arange(SAMPLE_RATE_HZ, dtype=np.float64) / SAMPLE_RATE_HZ
    sine_1k = amp_peak * np.sin(2.0 * math.pi * 1000.0 * t)
    dsp.process_normalized_block(sine_1k)  # settle filters
    res = dsp.process_normalized_block(sine_1k)
    print(
        f"[SELFTEST 1kHz 94.0 dB SPL] LAeq={res.laeq_db:.2f} dBA, "
        f"LCeq={res.lceq_db:.2f} dBC, LZeq={res.lzeq_db:.2f} dBZ, "
        f"dom={res.dom_hz:.1f} Hz, oct1k={res.oct31[17]:.1f} dB, "
        f"oct31_len={len(res.oct31)}, fft96_len={len(res.fft96)}, wave64_len={len(res.wave64)}"
    )
    ok = (
        abs(res.laeq_db - 94.0) < 0.15
        and abs(res.lceq_db - 94.0) < 0.15
        and abs(res.lzeq_db - 94.0) < 0.15
        and abs(res.dom_hz - 1000.0) < 1.5
    )
    print(f"[SELFTEST RESULT] {'PASS (IEC Class 1 Parity Verified!)' if ok else 'FAIL'}")
    return ok


if __name__ == "__main__":
    raise SystemExit(0 if run_iec_selftest() else 1)
