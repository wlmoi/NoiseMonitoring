"""Streamlit dashboard for environmental sound classification and telemetry."""

from io import BytesIO
import json
from pathlib import Path

import numpy as np
import pandas as pd
from scipy.fft import dct
import streamlit as st
import torch

from audio import AudioConfig, features, load_wav, resample, segments
from dataset import KINDS
from evaluate import evaluate
from model import Classifier
from monitor import influx_snapshot, mqtt_snapshot, pi_status
from train import train

ROOT = Path(__file__).resolve().parent
RUNS = ROOT / 'runs'
torch.set_num_threads(2)
st.set_page_config(page_title='SUARA Sound Classifier', layout='wide')
st.title('SUARA Sound Classifier')
page = st.sidebar.radio('Page', ['Overview', 'Audio Analysis', 'Model Training', 'Evaluation', 'Device Monitoring'])


def monitoring():
    default = ('Not checked', [], 'Not checked', [], 'Not checked')
    return st.session_state.get('monitoring', default)


@st.cache_resource(max_entries=4)
def classifier(path, mtime):
    return Classifier(path)


def selected_checkpoint():
    path = Path(st.sidebar.text_input('Checkpoint path', str(RUNS / 'best.pt'))).expanduser()
    if not path.is_file():
        st.sidebar.caption('Train a model or enter a local checkpoint path.')
        return None
    try:
        model = classifier(str(path.resolve()), path.stat().st_mtime_ns)
    except Exception as error:
        st.sidebar.error(f'Checkpoint could not be loaded ({type(error).__name__}).')
        return None
    st.sidebar.caption(f'{model.checkpoint["kind"]} · {len(model.classes)} classes')
    if model.checkpoint['kind'] == 'synthetic':
        st.warning('Synthetic smoke-test model. Results have no environmental interpretation.')
    return model


def show_history(history):
    st.line_chart(pd.DataFrame(history).set_index('epoch')[['train_loss', 'val_loss']])


def show_measurements(rows):
    if not rows:
        st.info('No telemetry available. Demo mode displays no simulated levels.')
        return
    frame = pd.DataFrame(rows)
    frame['time'] = pd.to_datetime(frame['time'], utc=True, format='mixed')
    frame = frame.sort_values('time')
    st.metric('Latest reported LAeq', f'{frame.iloc[-1]["LAeq"]:.1f} dB(A)')
    st.line_chart(frame, x='time', y='LAeq', color='device')
    st.dataframe(frame, hide_index=True)
    st.download_button('Download measurements', frame.to_csv(index=False), 'measurements.csv', 'text/csv')


if page == 'Overview':
    model = selected_checkpoint()
    left, right = st.columns(2)
    left.metric('Classifier', 'Ready' if model else 'No checkpoint')
    right.metric('Classifier input', f'{(model.config if model else AudioConfig()).rate / 1000:g} kHz')
    st.caption('ESP32 USB format in repository: 48 kHz. Device status is checked on the monitoring page.')
    prediction = st.session_state.get('latest')
    st.write('Latest classification:', prediction or 'No recording classified in this session.')
    _, mqtt_rows, _, influx_rows, _ = monitoring()
    show_measurements(influx_rows or mqtt_rows)

elif page == 'Audio Analysis':
    model = selected_checkpoint()
    source = st.radio('Input', ['Upload WAV', 'Record microphone'], horizontal=True)
    audio = (st.file_uploader('WAV recording', type='wav') if source == 'Upload WAV'
             else st.audio_input('Record in your browser', sample_rate=48000))
    if audio:
        raw = audio.getvalue()
        try:
            samples, meta = load_wav(BytesIO(raw))
            config = model.config if model else AudioConfig()
            st.audio(raw, format='audio/wav')
            st.write(f'{meta["duration"]:.2f} s · {meta["rate"]:,} Hz · {meta["channels"]} channel(s) · {meta["dtype"]}')
            if meta['clipped_fraction']:
                st.warning(f'{meta["clipped_fraction"]:.2%} of input samples near or above full scale.')
            stride = max(1, len(samples) // 8000)
            time = np.arange(0, len(samples), stride) / meta['rate']
            st.line_chart(pd.DataFrame({'seconds': time, 'amplitude (full scale)': samples[::stride]}), x='seconds')
            window = next(segments(resample(samples, meta['rate'], config.rate), config), None)
            if window is None:
                st.info('Recording is silent or below the classifier input floor.')
            else:
                spectrogram = features(window, config)
                mfcc = st.checkbox('Show MFCC instead of log-Mel')
                data = dct(spectrogram, type=2, axis=0, norm='ortho')[:13] if mfcc else spectrogram
                low, high = np.percentile(data, [2, 98])
                image = np.uint8(255 * np.clip((data - low) / max(high - low, 1e-6), 0, 1))
                st.image(np.flipud(image), clamp=True, width='stretch',
                         caption=f'{"MFCC" if mfcc else "Log-Mel"} · first active window · time left to right')
            if model:
                threshold = st.slider('Minimum confidence', 0.0, 1.0, float(model.checkpoint['threshold']))
                if st.button('Classify', type='primary'):
                    result = model.predict(samples, meta['rate'], threshold)
                    st.session_state['latest'] = {'label': result['label'], 'model': model.path.name,
                                                  'dataset': model.checkpoint['kind']}
                    st.subheader(result['label'])
                    st.caption(f'{result["segments"]} active windows · {result["reason"]}. Scores are model outputs.')
                    if result['probabilities']:
                        st.bar_chart(pd.Series(result['probabilities'], name='Probability'))
        except (OSError, ValueError, RuntimeError) as error:
            st.error(f'Audio could not be processed: {error}')

elif page == 'Model Training':
    selected_checkpoint()
    kind = st.selectbox('Dataset type', KINDS)
    directory = st.text_input('Dataset directory')
    output = st.text_input('Save checkpoint', str(RUNS / 'best.pt'))
    epochs = st.number_input('Epochs', min_value=1, value=20)
    patience = st.number_input('Early stopping patience', min_value=1, value=5)
    batch = st.number_input('Batch size', min_value=1, value=32)
    lr = st.number_input('Learning rate', min_value=0.000001, value=0.001, format='%.6f')
    device = st.selectbox('Training device', ['auto', 'cpu', 'cuda'])
    seed = st.number_input('Random seed', min_value=0, value=42)
    fold = st.number_input('Test fold', min_value=1, max_value=10, value=10) if kind == 'urban' else 10
    if kind == 'synthetic':
        st.warning('Synthetic data is for smoke testing only.')
    if st.button('Start training', type='primary', disabled=not (directory and output)):
        progress_bar, curve = st.progress(0.0, text='Validating data'), st.empty()

        def progress(history):
            step = history[-1]['epoch']
            progress_bar.progress(step / epochs, text=f'Epoch {step}/{epochs}')
            with curve.container():
                show_history(history)

        try:
            train(directory, kind, output, epochs=epochs, batch=batch, lr=lr, test_fold=fold,
                  patience=patience, seed=seed, device=device, progress=progress)
            progress_bar.progress(1.0, text='Training finished')
            st.success(f'Best validation checkpoint saved to {output}. Set the sidebar path to load it.')
        except Exception as error:
            st.error(f'Training failed: {error}')

elif page == 'Evaluation':
    model = selected_checkpoint()
    directory = st.text_input('Dataset directory (also used to play examples)')
    external = st.checkbox('Evaluate independent microphone test recordings')
    report_file = st.file_uploader('Open existing JSON report', type='json')
    if st.button('Evaluate checkpoint', disabled=not (model and directory)):
        try:
            kind = 'custom' if external else model.checkpoint['kind']
            report = evaluate(directory, kind, model.path, external=external)
            st.session_state['report'] = report
        except Exception as error:
            st.error(f'Evaluation failed: {error}')
    try:
        report = json.loads(report_file.getvalue()) if report_file else st.session_state.get('report')
        if report:
            if report['kind'] == 'synthetic':
                st.warning('Synthetic smoke-test results')
            columns = st.columns(3)
            for column, name, key in zip(columns, ['Accuracy', 'Macro-F1', 'Coverage'], ['accuracy', 'macro_f1', 'coverage']):
                column.metric(name, f'{report[key]:.1%}')
            st.caption(f'Threshold {report["threshold"]:.2f} · {report["threshold_method"]}')
            st.write({key: report[key] for key in ('latency_ms_median', 'latency_ms_p95', 'checkpoint_bytes', 'peak_sampled_process_rss_bytes')})
            st.subheader('Confusion matrix')
            st.dataframe(pd.DataFrame(report['confusion'], index=[r['class'] for r in report['per_class']],
                                      columns=report['prediction_columns']))
            st.dataframe(report['per_class'], hide_index=True)
            show_history(report['history'])
            example = st.selectbox('Audio example', report['predictions'], format_func=lambda row: row['file'])
            if example:
                st.write(example)
                base = Path(directory).resolve()
                file = (base / example['file']).resolve()
                if directory and file.is_relative_to(base) and file.suffix.lower() == '.wav' and file.is_file():
                    st.audio(str(file))
            st.download_button('Export evaluation', json.dumps(report, indent=2), 'evaluation.json', 'application/json')
    except (KeyError, TypeError, ValueError, OSError) as error:
        st.error(f'Could not display evaluation report: {error}')

else:
    if st.button('Check connections and load measurements'):
        try:
            mqtt_state, mqtt_rows = mqtt_snapshot()
        except (ValueError, OSError, ImportError) as error:
            mqtt_state, mqtt_rows = f'Connection failed ({type(error).__name__})', []
        influx_state, influx_rows = influx_snapshot()
        st.session_state['monitoring'] = mqtt_state, mqtt_rows, influx_state, influx_rows, pi_status()
    mqtt_state, mqtt_rows, influx_state, influx_rows, pi = monitoring()
    st.write(f'MQTT · {mqtt_state}')
    st.write(f'Raspberry Pi · {pi}')
    st.write(f'InfluxDB · {influx_state}')
    feeds = {'MQTT snapshot': mqtt_rows, 'InfluxDB history': influx_rows}
    source = st.radio('Measurement source', list(feeds), index=int(bool(influx_rows)), horizontal=True)
    show_measurements(feeds[source])
