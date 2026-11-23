"""Manifest validation, split isolation and a synthetic smoke-test fixture."""

import argparse
import csv
from hashlib import sha256
from pathlib import Path
import re

import numpy as np
from scipy.io import wavfile
from torch.utils.data import Dataset

from audio import active, features, load_wav, resample, segments

URBAN = ('air_conditioner', 'car_horn', 'children_playing', 'dog_bark', 'drilling',
         'engine_idling', 'gun_shot', 'jackhammer', 'siren', 'street_music')
KINDS = ('urban', 'custom', 'synthetic')


def manifest(root, kind):
    root = Path(root).resolve()
    urban = kind == 'urban'
    with (root / ('metadata/UrbanSound8K.csv' if urban else 'manifest.csv')).open(
        encoding='utf-8-sig', newline=''
    ) as handle:
        records = list(csv.DictReader(handle))
    if not records:
        raise ValueError('Dataset manifest is empty')
    classes = URBAN if urban else tuple(sorted({record['label'].strip() for record in records}))
    if not classes or '' in classes or 'Unknown / Uncertain' in classes:
        raise ValueError('Expected nonempty class names distinct from the rejection label')
    groups, files, digests, rows = {}, set(), {}, []
    for record in records:
        if urban:
            fold, name = int(record['fold']), record['slice_file_name']
            match = re.fullmatch(r'(\d+)-(\d+)-\d+-\d+\.wav', name)
            index, group = int(record['classID']), record['fsID']
            if (not match or match.groups() != (group, str(index)) or not 0 <= index < 10
                    or record['class'] != classes[index] or not 1 <= fold <= 10):
                raise ValueError(f'Invalid UrbanSound8K metadata for {name}')
            relative = f'audio/fold{fold}/{name}'
        else:
            fold, relative, group = record['split'], record['path'], record['group'].strip()
            index = classes.index(record['label'].strip())
            if fold not in {'train', 'val', 'test'} or not group:
                raise ValueError('Expected split train/val/test and a nonempty recording group')
        path = (root / relative).resolve()
        if (not path.is_relative_to(root) or Path(relative).is_absolute()
                or path.suffix.lower() != '.wav' or path in files):
            raise ValueError(f'Invalid or repeated WAV path: {relative}')
        if groups.setdefault(group, fold) != fold:
            raise ValueError(f'Recording group appears in multiple partitions: {group}')
        files.add(path)
        rows.append({'path': path, 'relative': relative, 'fold': fold, 'index': index, 'group': group})
    if urban and (len(rows) != 8732 or {row['fold'] for row in rows} != set(range(1, 11))):
        raise ValueError('Expected all 8,732 official clips across ten folds')
    return rows, classes


def fingerprint(samples, rate):
    canonical = resample(samples, rate, 16000).astype('<f4', copy=False)
    return sha256(canonical.tobytes()).hexdigest()


def validate(rows, config, kind):
    digests = {}
    for row in rows:
        try:
            samples, metadata = load_wav(row['path'])
        except (ValueError, OSError) as error:
            raise ValueError(f"{row['relative']}: {error}") from error
        if kind == 'urban' and metadata['duration'] > 4.02:
            raise ValueError(f"{row['relative']}: UrbanSound8K excerpt exceeds 4 s")
        row['metadata'] = metadata
        row['active'] = bool(active(resample(samples, metadata['rate'], config.rate), config))
        digest = fingerprint(samples, metadata['rate'])
        row['hash'] = digest
        if (kind != 'urban' and row['active']
                and digests.setdefault(digest, row['fold']) != row['fold']):
            raise ValueError(f"Duplicate audio across partitions: {row['relative']}")
    return rows


def holdout_identity(rows, classes):
    return sorted([row['hash'], classes[row['index']], row['group']] for row in rows)


def split(rows, kind, test_fold=10):
    if kind == 'urban':
        if not 1 <= test_fold <= 10:
            raise ValueError('Test fold must be between 1 and 10')
        val = test_fold % 10 + 1
        return ([r for r in rows if r['fold'] not in {val, test_fold}],
                [r for r in rows if r['fold'] == val], [r for r in rows if r['fold'] == test_fold])
    return tuple([r for r in rows if r['fold'] == name] for name in ('train', 'val', 'test'))


class Clips(Dataset):
    def __init__(self, rows, config, rng=None):
        self.rows = [row for row in rows if row['active']]
        self.config, self.rng = config, rng

    def __len__(self):
        return len(self.rows)

    def __getitem__(self, index):
        row = self.rows[index]
        samples, meta = load_wav(row['path'])
        windows = list(segments(resample(samples, meta['rate'], self.config.rate), self.config))
        window = windows[0] if self.rng is None else windows[self.rng.integers(len(windows))]
        return features(window, self.config, self.rng)[None], row['index']


def synthetic(root):
    root = Path(root)
    root.mkdir(parents=True, exist_ok=True)
    with (root / 'manifest.csv').open('x', newline='', encoding='utf-8') as handle:
        writer = csv.writer(handle)
        writer.writerow(('path', 'label', 'split', 'group'))
        rng = np.random.default_rng(42)
        t = np.arange(8000) / 16000
        for partition in ('train', 'val', 'test'):
            for label, frequency in [('low_tone', 300), ('high_tone', 1600)]:
                for index in range(3):
                    group = f'{partition}_{label}_{index}'
                    samples = 0.4 * np.sin(2 * np.pi * (frequency + rng.uniform(-30, 30)) * t)
                    wavfile.write(root / f'{group}.wav', 16000, (samples * 32767).astype(np.int16))
                    writer.writerow((f'{group}.wav', label, partition, group))


if __name__ == '__main__':
    from audio import AudioConfig

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kind', choices=KINDS)
    parser.add_argument('root', type=Path)
    parser.add_argument('--generate', action='store_true')
    parser.add_argument('--export', type=Path, help='Write original WAV metadata as JSON')
    args = parser.parse_args()
    if args.generate:
        if args.kind != 'synthetic':
            parser.error('--generate only supports synthetic smoke data')
        synthetic(args.root)
    data, labels = manifest(args.root, args.kind)
    validate(data, AudioConfig(), args.kind)
    print(f'{args.kind}: {len(data)} WAVs, {sum(not r["active"] for r in data)} silent, classes={labels}')
    if args.export:
        import json

        args.export.write_text(json.dumps([{k: v for k, v in row.items() if k != 'path'}
                                           for row in data], indent=2), encoding='utf-8')
