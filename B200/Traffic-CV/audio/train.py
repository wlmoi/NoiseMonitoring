"""Train a log-Mel CNN from random initialization."""

import argparse
from dataclasses import asdict
import os
from pathlib import Path
import random
from uuid import uuid4

import numpy as np
import torch
from torch import nn
from torch.utils.data import DataLoader

from audio import AudioConfig
from dataset import Clips, KINDS, holdout_identity, manifest, split, validate
from model import SoundCNN


def epoch(model, loader, device, optimizer=None):
    model.train(optimizer is not None)
    total = 0.0
    with torch.set_grad_enabled(optimizer is not None):
        for inputs, targets in loader:
            if optimizer is not None:
                optimizer.zero_grad(set_to_none=True)
            loss = nn.functional.cross_entropy(model(inputs.to(device)), targets.to(device))
            if optimizer is not None:
                loss.backward()
                optimizer.step()
            total += float(loss.detach()) * len(targets)
    return total / len(loader.dataset)


def train(root, kind, output, *, test_fold=10, epochs=20, batch=32, lr=0.001,
          patience=5, seed=42, device='auto', progress=None, prepared=None, threshold=0.6):
    if min(epochs, batch, patience) < 1 or lr <= 0 or not 0 <= threshold <= 1:
        raise ValueError('Invalid training hyperparameters')
    os.environ.setdefault('CUBLAS_WORKSPACE_CONFIG', ':4096:8')
    random.seed(seed)
    torch.manual_seed(seed)
    torch.use_deterministic_algorithms(True, warn_only=True)
    torch.backends.cudnn.benchmark = False
    torch.set_num_threads(2)
    if device == 'auto':
        device = 'cuda' if torch.cuda.is_available() else 'cpu'
    config = AudioConfig()
    rows, classes = prepared if prepared is not None else manifest(root, kind)
    if prepared is None:
        validate(rows, config, kind)
    if len(classes) < 2:
        raise ValueError('Training requires at least two classes')
    training, validation, test = split(rows, kind, test_fold)
    train_data = Clips(training, config, np.random.default_rng(seed))
    val_data = Clips(validation, config)
    if not len(val_data) or not any(row['active'] for row in test):
        raise ValueError('Validation and test partitions need non-silent examples')
    if {r['index'] for r in train_data.rows} != set(range(len(classes))):
        raise ValueError('Every class needs a non-silent training example')
    training_loader = DataLoader(train_data, batch_size=batch, shuffle=True,
                                 generator=torch.Generator().manual_seed(seed))
    validation_loader = DataLoader(val_data, batch_size=batch)
    model = SoundCNN(len(classes)).to(device)
    optimizer = torch.optim.AdamW(model.parameters(), lr=lr)
    scheduler = torch.optim.lr_scheduler.ReduceLROnPlateau(optimizer, patience=max(0, patience // 3))
    history, best = [], float('inf')
    for step in range(1, epochs + 1):
        train_loss = epoch(model, training_loader, device, optimizer)
        val_loss = epoch(model, validation_loader, device)
        if not np.isfinite([train_loss, val_loss]).all():
            raise ValueError('Training produced a non-finite loss')
        history.append({'epoch': step, 'train_loss': train_loss, 'val_loss': val_loss,
                        'lr': optimizer.param_groups[0]['lr']})
        scheduler.step(val_loss)
        if val_loss < best:
            best, best_step = val_loss, step
            weights = {key: value.detach().cpu().clone() for key, value in model.state_dict().items()}
        if progress:
            progress(history)
        if step - best_step >= patience:
            break
    result = {'version': 1, 'weights': weights, 'classes': list(classes), 'audio': asdict(config),
              'kind': kind, 'test_fold': test_fold, 'history': history, 'best_epoch': best_step,
              'threshold': threshold, 'threshold_method': 'operator-set heuristic; not calibrated',
              'fit_hashes': sorted({r['hash'] for r in training + validation}),
              'fit_groups': sorted({r['group'] for r in training + validation}),
              'holdout': holdout_identity(test, classes),
              'settings': {'epochs': epochs, 'batch': batch, 'lr': lr, 'patience': patience,
                           'seed': seed, 'device': device}}
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_name(f'.{output.name}.{uuid4().hex}.tmp')
    try:
        torch.save(result, temporary)
        temporary.replace(output)
    finally:
        temporary.unlink(missing_ok=True)
    return history


def add_options(parser):
    parser.add_argument('kind', choices=KINDS)
    parser.add_argument('root', type=Path)
    parser.add_argument('--epochs', type=int, default=20)
    parser.add_argument('--batch', type=int, default=32)
    parser.add_argument('--lr', type=float, default=0.001)
    parser.add_argument('--patience', type=int, default=5)
    parser.add_argument('--seed', type=int, default=42)
    parser.add_argument('--device', choices=('auto', 'cpu', 'cuda'), default='auto')
    parser.add_argument('--threshold', type=float, default=0.6)


def print_progress(history):
    print(history[-1], flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    add_options(parser)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--test-fold', type=int, default=10)
    train(**vars(parser.parse_args()), progress=print_progress)
