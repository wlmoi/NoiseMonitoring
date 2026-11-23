"""Compact CNN and independent checkpoint inference."""

from pathlib import Path

import numpy as np
import torch
from torch import nn

from audio import AudioConfig, features, load_wav, resample, segments


class SoundCNN(nn.Sequential):
    def __init__(self, classes):
        super().__init__(
            nn.Conv2d(1, 8, 3, padding=1), nn.BatchNorm2d(8), nn.ReLU(), nn.MaxPool2d(2),
            nn.Conv2d(8, 16, 3, padding=1), nn.BatchNorm2d(16), nn.ReLU(), nn.MaxPool2d(2),
            nn.Conv2d(16, 24, 3, padding=1), nn.BatchNorm2d(24), nn.ReLU(),
            nn.AdaptiveAvgPool2d((4, 1)), nn.Flatten(), nn.Linear(96, classes),
        )

    def forward(self, inputs):
        return super().forward((inputs + 8) / 8)


class Classifier:
    def __init__(self, path, device='cpu'):
        self.device = device
        self.path = Path(path)
        self.checkpoint = torch.load(self.path, map_location=device, weights_only=True)
        if self.checkpoint['version'] != 1:
            raise ValueError('Unsupported checkpoint version')
        self.config = AudioConfig(**self.checkpoint['audio'])
        self.classes = self.checkpoint['classes']
        self.model = SoundCNN(len(self.classes)).to(device)
        self.model.load_state_dict(self.checkpoint['weights'])
        self.model.eval()

    @torch.inference_mode()
    def predict(self, samples, rate, threshold=None):
        threshold = self.checkpoint['threshold'] if threshold is None else threshold
        if not 0 <= threshold <= 1:
            raise ValueError('Threshold must be between 0 and 1')
        windows = segments(resample(samples, rate, self.config.rate), self.config)
        probabilities = []
        for window in windows:
            tensor = torch.from_numpy(features(window, self.config)[None, None]).to(self.device)
            probabilities.append(self.model(tensor).softmax(1).cpu().numpy()[0])
        if not probabilities:
            return {'label': 'Unknown / Uncertain', 'reason': 'silence', 'probabilities': {}, 'segments': 0}
        scores = np.mean(probabilities, axis=0)
        best = scores.argmax()
        return {'label': self.classes[best] if scores[best] >= threshold else 'Unknown / Uncertain',
                'reason': 'classified' if scores[best] >= threshold else 'below_threshold',
                'probabilities': dict(zip(self.classes, map(float, scores))), 'segments': len(probabilities)}

    def predict_wav(self, source, threshold=None):
        samples, meta = load_wav(source)
        return self.predict(samples, meta['rate'], threshold)


if __name__ == '__main__':
    import argparse
    import json

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('checkpoint')
    parser.add_argument('wav')
    parser.add_argument('--threshold', type=float)
    args = parser.parse_args()
    torch.set_num_threads(2)
    print(json.dumps(Classifier(args.checkpoint).predict_wav(args.wav, args.threshold), indent=2))
