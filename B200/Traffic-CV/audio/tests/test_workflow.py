from io import BytesIO, StringIO
import json
from pathlib import Path

import numpy as np
import pytest
from scipy.io import wavfile
import streamlit as st
from streamlit.testing.v1 import AppTest
import torch

from audio import AudioConfig, features, load_wav, resample
from dataset import URBAN, manifest, split, synthetic
from evaluate import evaluate, save_report
from model import Classifier, SoundCNN
from monitor import influx_snapshot, measurement, mqtt_snapshot, pi_status
from pi_worker import run
from train import train


def test_wav_and_features():
    rate = 48000
    wave = np.sin(2 * np.pi * 400 * np.arange(rate) / rate)
    raw = BytesIO()
    wavfile.write(raw, rate, (np.column_stack((wave, wave)) * 32767).astype(np.int16))
    raw.seek(0)
    mono, meta = load_wav(raw)
    assert meta['channels'] == 2 and meta['duration'] == 1 and meta['clipped_fraction'] > 0
    converted = resample(mono, rate, 16000)
    assert converted.shape == (16000,)
    assert abs(np.fft.rfft(converted).__abs__().argmax() - 400) <= 1
    assert features(converted, AudioConfig()).shape == (64, 397)
    with pytest.raises(ValueError, match='silent'):
        features(np.zeros(16000), AudioConfig())
    with pytest.raises(ValueError):
        load_wav(BytesIO(b'not audio'))


def test_labels_and_official_fold_rotation():
    assert URBAN == ('air_conditioner', 'car_horn', 'children_playing', 'dog_bark', 'drilling',
                     'engine_idling', 'gun_shot', 'jackhammer', 'siren', 'street_music')
    rows = [{'fold': n} for n in range(1, 11)]
    for n in range(1, 11):
        training, validation, test = split(rows, 'urban', n)
        assert len(training) == 8 and test == [rows[n - 1]]
        assert validation == [rows[n % 10]] and test[0] not in training


def test_missing_data_and_group_leak(tmp_path):
    with pytest.raises(FileNotFoundError):
        manifest(tmp_path, 'urban')
    (tmp_path / 'manifest.csv').write_text('path,label,split,group\na.wav,a,train,g\nb.wav,b,test,g\n')
    with pytest.raises(ValueError, match='multiple partitions'):
        manifest(tmp_path, 'custom')


@pytest.fixture(scope='module')
def trained(tmp_path_factory):
    root = tmp_path_factory.mktemp('sound')
    synthetic(root)
    path = root / 'best.pt'
    history = train(root, 'synthetic', path, epochs=2, batch=2, device='cpu')
    return root, path, history


def test_training_evaluation_inference_and_pi(trained):
    root, path, history = trained
    classifier = Classifier(path)
    torch.manual_seed(42)
    untrained = SoundCNN(2)
    assert not torch.equal(classifier.model[0].weight, untrained[0].weight)
    result = classifier.predict_wav(root / 'test_low_tone_0.wav')
    assert len(result['probabilities']) == 2 and sum(result['probabilities'].values()) == pytest.approx(1)
    assert classifier.predict(np.zeros(16000), 16000)['reason'] == 'silence'
    assert classifier.predict_wav(root / 'test_low_tone_0.wav', 1)['label'] == 'Unknown / Uncertain'
    report = evaluate(root, 'synthetic', path)
    assert len(report['predictions']) == 6 and report['history'] == history
    assert sum(map(sum, report['confusion'])) == 6
    assert report['checkpoint_bytes'] > 0 and report['latency_ms_median'] > 0
    save_report(report, root / 'report.json')
    assert json.loads((root / 'report.json').read_text())['kind'] == 'synthetic'
    output = StringIO()
    run(BytesIO(bytes(16000 * 4 * 2)), classifier, 16000, output, StringIO())
    assert json.loads(output.getvalue())['reason'] == 'silence'


def test_unconfigured_services(monkeypatch):
    for key in ('NOISE_MQTT_HOST', 'NOISE_INFLUX_URL', 'NOISE_PI_HOST'):
        monkeypatch.delenv(key, raising=False)
    assert mqtt_snapshot() == influx_snapshot() == ('Not configured', [])
    assert pi_status() == 'Not configured'
    assert measurement('{"leq_total_weighted_a":57.2}')['LAeq'] == 57.2
    with pytest.raises(ValueError):
        measurement('{"laeq":57.2}')


def test_streamlit_pages(trained, monkeypatch):
    for key in ('NOISE_MQTT_HOST', 'NOISE_INFLUX_URL', 'NOISE_PI_HOST'):
        monkeypatch.delenv(key, raising=False)
    root, path, _ = trained
    app = AppTest.from_file(str(Path(__file__).resolve().parents[1] / 'app.py')).run()
    assert not app.exception
    app.sidebar.text_input[0].set_value(str(path)).run()
    assert app.metric[0].value == 'Ready'
    for page in ('Audio Analysis', 'Model Training', 'Evaluation', 'Device Monitoring'):
        app.sidebar.radio[0].set_value(page).run()
        assert not app.exception
        if page == 'Audio Analysis':
            raw = (root / 'test_low_tone_0.wav').read_bytes()
            with monkeypatch.context() as patch:
                patch.setattr(st, 'file_uploader', lambda *args, **kwargs: BytesIO(raw))
                app.run()
                assert not app.error and not app.exception
                next(button for button in app.button if button.label == 'Classify').click().run()
                assert app.session_state['latest']['dataset'] == 'synthetic'
        if page == 'Evaluation':
            next(field for field in app.text_input if field.label.startswith('Dataset directory')).set_value(str(root)).run()
            app.button[0].click().run()
            assert not app.exception and len(app.metric) == 3 and not app.error
    app.button[0].click().run()
    assert not app.exception and 'Not configured' in app.markdown[0].value
