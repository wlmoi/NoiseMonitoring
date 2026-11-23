"""Evaluate a checkpoint on its held-out test set, or run 10-fold UrbanSound8K CV."""

import argparse
import json
from pathlib import Path
from statistics import mean, median, stdev
from time import perf_counter

import numpy as np
import psutil
import torch

from audio import AudioConfig
from dataset import holdout_identity, manifest, split, validate
from model import Classifier
from train import add_options, print_progress, train

UNKNOWN = 'Unknown / Uncertain'


def metrics(matrix, classes):
    per_class = []
    for i, label in enumerate(classes):
        tp, support, predicted = matrix[i, i], matrix[i, :].sum(), matrix[:, i].sum()
        per_class.append({'class': label, 'precision': float(tp / predicted) if predicted else 0,
                          'recall': float(tp / support) if support else 0,
                          'f1': float(2 * tp / (predicted + support)) if predicted + support else 0,
                          'support': int(support)})
    return {'accuracy': float(np.trace(matrix) / matrix.sum()),
            'macro_f1': mean(row['f1'] for row in per_class), 'per_class': per_class,
            'confusion': matrix.tolist(), 'prediction_columns': [*classes, UNKNOWN],
            'coverage': float(1 - matrix[:, -1].sum() / matrix.sum())}


def evaluate(root, kind, checkpoint, *, external=False, threshold=None, prepared=None):
    torch.set_num_threads(2)
    classifier = Classifier(checkpoint)
    state, classes = classifier.checkpoint, classifier.classes
    rows, labels = prepared if prepared is not None else manifest(root, kind)
    if prepared is None:
        validate(rows, classifier.config, kind)
    rows = split(rows, kind, state['test_fold'])[2]
    if not rows or not set(labels) <= set(classes):
        raise ValueError('Test set is empty or contains unknown class names')
    if external:
        if kind != 'custom' or state['kind'] == 'synthetic':
            raise ValueError('External microphone evaluation requires custom data and a real checkpoint')
        if {r['hash'] for r in rows} & set(state['fit_hashes']):
            raise ValueError('External test overlaps fit audio')
        if state['kind'] == 'custom' and {r['group'] for r in rows} & set(state['fit_groups']):
            raise ValueError('External test overlaps fit recording groups')
    elif kind != state['kind'] or holdout_identity(rows, labels) != state['holdout']:
        raise ValueError('Test set does not match the checkpoint holdout; use --external for new microphone audio')
    matrix = np.zeros((len(classes), len(classes) + 1), dtype=int)
    classifier.predict_wav(rows[0]['path'], threshold)  # warm-up, excluded from timing
    process = psutil.Process()
    predictions, times, rss = [], [], []
    for row in rows:
        start = perf_counter()
        result = classifier.predict_wav(row['path'], threshold)
        times.append((perf_counter() - start) * 1000)
        rss.append(process.memory_info().rss)
        truth = labels[row['index']]
        predicted = result['label']
        matrix[classes.index(truth), classes.index(predicted) if predicted in classes else -1] += 1
        predictions.append({'file': row['relative'], 'truth': truth, **result})
    return {'kind': kind, 'external': external, 'test_fold': state['test_fold'] if kind == 'urban' else None,
            'threshold': state['threshold'] if threshold is None else threshold,
            'threshold_method': state['threshold_method'], 'history': state['history'],
            'checkpoint_bytes': Path(checkpoint).stat().st_size, 'parameters': sum(p.numel() for p in classifier.model.parameters()),
            'latency_ms_median': median(times), 'latency_ms_p95': float(np.percentile(times, 95)),
            'peak_sampled_process_rss_bytes': max(rss), 'predictions': predictions,
            **metrics(matrix, classes)}


def save_report(report, path):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(report, indent=2, allow_nan=False), encoding='utf-8')


def cross_validate(root, output, **options):
    rows, labels = manifest(root, 'urban')
    prepared = validate(rows, AudioConfig(), 'urban'), labels
    folds = []
    for fold in range(1, 11):
        checkpoint = output / f'fold-{fold}.pt'
        train(root, 'urban', checkpoint, test_fold=fold, prepared=prepared,
              progress=print_progress, **options)
        report = evaluate(root, 'urban', checkpoint, prepared=prepared)
        save_report(report, output / f'fold-{fold}.json')
        folds.append(report)
    summary = {metric: {'mean': mean(r[metric] for r in folds), 'sample_sd': stdev(r[metric] for r in folds)}
               for metric in ('accuracy', 'macro_f1', 'coverage')}
    save_report({'folds': list(range(1, 11)), **summary}, output / 'summary.json')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    single = commands.add_parser('checkpoint', help='Evaluate one held-out test set')
    single.add_argument('kind', choices=('urban', 'custom', 'synthetic'))
    single.add_argument('root', type=Path)
    single.add_argument('checkpoint', type=Path)
    single.add_argument('--external', action='store_true')
    single.add_argument('--threshold', type=float)
    single.add_argument('--output', type=Path, required=True)
    cv = commands.add_parser('cv', help='Run all ten official UrbanSound8K folds')
    add_options(cv)
    cv.add_argument('--output', type=Path, required=True)
    args = vars(parser.parse_args())
    command, output = args.pop('command'), args.pop('output')
    if command == 'cv':
        if args.pop('kind') != 'urban':
            parser.error('cv only supports UrbanSound8K')
        cross_validate(output=output, **args)
    else:
        save_report(evaluate(**args), output)
