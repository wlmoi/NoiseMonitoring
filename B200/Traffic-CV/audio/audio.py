"""Shared WAV decoding and feature extraction for training and inference."""

from dataclasses import dataclass
from functools import lru_cache
from math import gcd
import warnings

import numpy as np
from scipy import fft, signal
from scipy.io import wavfile


@dataclass(frozen=True)
class AudioConfig:
    rate: int = 16000
    seconds: float = 4.0
    n_fft: int = 512
    hop: int = 160
    mels: int = 64
    silence_rms: float = 1e-4

    @property
    def samples(self):
        return round(self.rate * self.seconds)


def load_wav(source):
    with warnings.catch_warnings(record=True) as caught:
        warnings.simplefilter('always', wavfile.WavFileWarning)
        rate, raw = wavfile.read(source)
    if any('premature' in str(item.message).lower() for item in caught):
        raise ValueError('Truncated WAV file')
    channels = 1 if raw.ndim == 1 else raw.shape[1]
    if not 8000 <= rate <= 384000 or channels not in (1, 2):
        raise ValueError('Expected mono/stereo WAV at 8–384 kHz')
    duration = len(raw) / rate
    if not 0.02 <= duration <= 120:
        raise ValueError('Expected WAV duration from 20 ms to 120 s')
    dtype = str(raw.dtype)
    if raw.dtype.kind == 'i':
        signal_data = raw.astype(np.float32) / -float(np.iinfo(raw.dtype).min)
    elif raw.dtype == np.uint8:
        signal_data = (raw.astype(np.float32) - 128) / 128
    elif raw.dtype.kind == 'f':
        signal_data = raw.astype(np.float32)
    else:
        raise ValueError('Unsupported WAV sample format')
    if not np.isfinite(signal_data).all():
        raise ValueError('WAV contains non-finite samples')
    clipped = float(np.mean(np.abs(signal_data) >= 0.999))
    if channels == 2:
        signal_data = signal_data.mean(axis=1)
    return signal_data, {'rate': rate, 'channels': channels, 'duration': duration,
                         'dtype': dtype, 'clipped_fraction': clipped}


def resample(samples, rate, target):
    if rate == target:
        return samples
    divisor = gcd(rate, target)
    return signal.resample_poly(samples, target // divisor, rate // divisor)


def active(samples, config):
    centered = samples - samples.mean()
    return np.sqrt(np.mean(centered ** 2)) >= config.silence_rms


def segments(samples, config):
    for start in range(0, len(samples), config.samples):
        segment = samples[start:start + config.samples]
        if active(segment, config):
            yield segment


@lru_cache(maxsize=8)
def mel_bank(config):
    frequencies = np.fft.rfftfreq(config.n_fft, 1 / config.rate)
    upper = 2595 * np.log10(1 + (config.rate / 2) / 700)
    edges = 700 * (10 ** (np.linspace(0, upper, config.mels + 2) / 2595) - 1)
    lower, mid, upper = (edges[index:index + config.mels, None] for index in range(3))
    return np.maximum(0, np.minimum((frequencies - lower) / (mid - lower),
                                    (upper - frequencies) / (upper - mid))).astype(np.float32)


def features(samples, config, rng=None):
    if not active(samples, config):
        raise ValueError('Audio is silent or below the classifier input floor')
    samples = samples - samples.mean()
    if rng is not None:
        samples = (samples * rng.uniform(0.75, 1.25)
                   + rng.normal(0, 0.003 * np.sqrt(np.mean(samples ** 2)), len(samples)))
    samples = samples[:config.samples]
    samples = np.pad(samples, (0, config.samples - len(samples))).astype(np.float32)
    frames = np.lib.stride_tricks.sliding_window_view(samples, config.n_fft)[::config.hop]
    power = np.abs(fft.rfft(frames * signal.windows.hann(config.n_fft, sym=False))) ** 2
    return np.log(np.maximum(mel_bank(config) @ power.T, 1e-10)).astype(np.float32)
