"""Classify a dedicated microphone stream (mono signed 16-bit little endian PCM)."""

import argparse
import json
from queue import Full, Queue
import sys
from threading import Thread
from time import perf_counter

import numpy as np
import psutil
import torch

from model import Classifier


def run(source, classifier, rate, output, log):
    queue = Queue(maxsize=2)
    size = round(rate * classifier.config.seconds) * 2
    process = psutil.Process()

    def consume():
        while (chunk := queue.get()) is not None:
            try:
                samples = np.frombuffer(chunk, dtype='<i2').astype(np.float32) / 32768
                start = perf_counter()
                result = classifier.predict(samples, rate)
                result['latency_ms'] = round((perf_counter() - start) * 1000, 2)
                result['process_rss_bytes'] = process.memory_info().rss
                print(json.dumps(result), file=output, flush=True)
            except (ValueError, RuntimeError, OSError) as error:
                print(f'Classification window failed: {error}', file=log, flush=True)

    worker = Thread(target=consume)
    worker.start()
    dropped = 0
    try:
        while len(chunk := source.read(size)) == size:
            try:
                queue.put_nowait(chunk)
            except Full:
                dropped += 1
    finally:
        queue.put(None)
        worker.join()
        if dropped:
            print(f'Dropped {dropped} audio windows while inference was busy', file=log)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('checkpoint')
    parser.add_argument('--rate', type=int, default=48000, choices=(16000, 44100, 48000))
    args = parser.parse_args()
    torch.set_num_threads(2)
    model = Classifier(args.checkpoint)
    if model.checkpoint['kind'] == 'synthetic':
        parser.error('Use a real dataset checkpoint for deployment')
    run(sys.stdin.buffer, model, args.rate, sys.stdout, sys.stderr)
