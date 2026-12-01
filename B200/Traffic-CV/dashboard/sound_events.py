"""Decode an uploaded recording and score real audio with YAMNet."""

from io import BytesIO
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from threading import Lock
import wave
from zipfile import ZipFile

import numpy as np

SAMPLE_RATE = 16_000
LIMIT_SECONDS = 180
WINDOW = 15_600
HOP = 8_000
MIN_SCORE = 0.15


class AudioInputError(ValueError):
    """The supplied recording cannot be analyzed."""


def decode_audio(data: bytes, limit_seconds: int = LIMIT_SECONDS) -> np.ndarray:
    from imageio_ffmpeg import get_ffmpeg_exe

    with TemporaryDirectory(prefix='b200-audio-') as directory:
        source = Path(directory) / 'recording'
        source.write_bytes(data)
        try:
            result = subprocess.run(
                [get_ffmpeg_exe(), '-nostdin', '-v', 'error',
                 '-protocol_whitelist', 'file,pipe',
                 '-format_whitelist', 'mov,matroska,wav,mp3',
                 '-i', str(source), '-map', '0:a:0',
                 '-af', 'aresample=async=1:first_pts=0',
                 '-t', str(limit_seconds), '-ac', '1', '-ar', str(SAMPLE_RATE),
                 '-f', 'f32le', 'pipe:1'],
                capture_output=True, timeout=45, check=False,
            )
        except subprocess.TimeoutExpired as error:
            raise AudioInputError('Pembacaan audio terlalu lama. Coba unggah potongan video yang lebih pendek.') from error
    if b'matches no streams' in result.stderr:
        raise AudioInputError('File ini tidak memiliki trek audio.')
    if result.returncode:
        raise AudioInputError('Trek audio tidak dapat dibaca. Coba ekspor sebagai MP4 dengan audio AAC atau sebagai WAV.')
    if not result.stdout:
        raise AudioInputError('Trek audio kosong pada bagian yang dianalisis.')
    return np.clip(np.frombuffer(result.stdout, dtype='<f4'), -1, 1)


def load_model(path: Path):
    from ai_edge_litert.interpreter import Interpreter

    with ZipFile(path) as metadata:
        labels = metadata.read('yamnet_label_list.txt').decode('utf-8').splitlines()
    interpreter = Interpreter(model_path=str(path), num_threads=2)
    interpreter.allocate_tensors()
    return interpreter, labels, Lock()


def classify(samples, interpreter, labels, lock):
    source = interpreter.get_input_details()[0]
    target = interpreter.get_output_details()[0]
    events = []
    peaks = {}
    for start in range(0, len(samples), HOP):
        window = samples[start:start + WINDOW]
        if start and len(window) <= WINDOW - HOP:
            break  # The last full window already covered this tail.
        if len(window) < WINDOW:
            window = np.pad(window, (0, WINDOW - len(window)))
        with lock:
            interpreter.set_tensor(source['index'], window.reshape(source['shape']))
            interpreter.invoke()
            scores = interpreter.get_tensor(target['index']).ravel()
        for index in np.argsort(scores)[-3:][::-1]:
            score = float(scores[index])
            if score < MIN_SCORE:
                break
            label = labels[index]
            peaks[label] = max(peaks.get(label, 0.0), score)
            events.append({
                'Mulai (s)': start / SAMPLE_RATE,
                'Akhir (s)': min(start + WINDOW, len(samples)) / SAMPLE_RATE,
                'Kelas AudioSet': label,
                'Skor model': score,
            })
    top = sorted(peaks.items(), key=lambda item: item[1], reverse=True)[:10]
    return events, [{'Kelas AudioSet': name, 'Skor tertinggi': score} for name, score in top]


def wave_bytes(samples):
    output = BytesIO()
    with wave.open(output, 'wb') as wav:
        wav.setparams((1, 2, SAMPLE_RATE, 0, 'NONE', 'not compressed'))
        wav.writeframes((samples * 32_767).astype('<i2').tobytes())
    return output.getvalue()
