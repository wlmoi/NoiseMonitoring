# SUARA environmental sound classifier

Train a compact CNN from random weights and classify actual WAV audio. LAeq is read from the existing measurement service and is independent of classification. The dashboard is intended for trusted local operators. Training and evaluation take local filesystem paths.

## Windows PowerShell

```powershell
Set-Location 'D:\NoiseMonitoring\NoiseMonitoring\B200\Traffic-CV\audio'
py -3.11 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe -m pytest
.\.venv\Scripts\python.exe train.py --help
.\.venv\Scripts\python.exe evaluate.py --help
.\.venv\Scripts\python.exe -m streamlit run app.py --server.address 127.0.0.1
```

On a configured CUDA installation PyTorch selects CUDA with `--device auto`. Use a separate virtual environment from the Traffic CV app. After activation, the entry points also work as `python train.py`, `python evaluate.py` and `streamlit run app.py`.

## Benchmark and microphone data

Download [UrbanSound8K](https://urbansounddataset.weebly.com/urbansound8k.html) and extract the official archive to `data/UrbanSound8K` with `metadata/UrbanSound8K.csv` and `audio/fold1` through `audio/fold10`. No dataset is bundled. From this directory, with this environment's `python` on PATH:

```text
python dataset.py urban data/UrbanSound8K --export data/urbansound-manifest.json
python train.py urban data/UrbanSound8K --test-fold 10 --output runs/best.pt
python evaluate.py checkpoint urban data/UrbanSound8K runs/best.pt --output runs/test.json
python evaluate.py cv urban data/UrbanSound8K --output runs/urban-cv
python model.py runs/best.pt path/to/recording.wav
```

Each CV run starts with new weights. It tests one official fold, uses the next cyclic fold for early stopping, and fits on the other eight. The CV export includes each fold's report and the mean and sample standard deviation across all ten. Lock hyperparameters and the abstention threshold before looking at test results. The default minimum softmax threshold of 0.60 is a heuristic. To calibrate it, select a threshold on validation data with a prespecified coverage/error target and pass `--threshold` to training before running test evaluation.

Custom data uses a `manifest.csv` at its root. Use at least two labels in training, and put all clips from one original recording session or source recording into the same `group` and split. Keep the microphone test group independent of fit and validation audio. Class names in an external test must match checkpoint class names.

```csv
path,label,split,group
wav/clip01.wav,car_horn,train,session01
wav/clip02.wav,siren,train,session02
wav/clip03.wav,car_horn,val,session03
wav/clip04.wav,siren,test,session04
```

```text
python dataset.py custom data/my-mic
python train.py custom data/my-mic --output runs/mic.pt
python evaluate.py checkpoint custom data/my-mic runs/mic.pt --output runs/mic.json
python evaluate.py checkpoint custom data/new-mic runs/best.pt --external --output runs/new-mic.json
```

Custom WAVs accept mono or stereo PCM/float, 8–384 kHz, 20 ms to 120 s. Validation checks recording groups, cross-split duplicate active waveforms, and decoding. Features use mono downmix, anti-aliasing polyphase resampling to 16 kHz, DC removal, 4 s windows, a Hann STFT (512 samples, 160 hop), and 64 log-Mel bands. Training samples one active window per clip per epoch and applies random gain/noise. Validation uses the first active window for loss. Inference averages scores over all active windows. Silence is excluded from fitting and logged as uncertain in evaluation. Waveform values are in digital full scale. They cannot establish SPL calibration.

## Software smoke test

```text
python dataset.py synthetic data/smoke --generate
python train.py synthetic data/smoke --device cpu --epochs 2 --output runs/smoke.pt
python evaluate.py checkpoint synthetic data/smoke runs/smoke.pt --output runs/smoke.json
python model.py runs/smoke.pt data/smoke/test_low_tone_0.wav
```

Load `runs/smoke.pt` in the Streamlit sidebar and upload `data/smoke/test_low_tone_0.wav` in Audio Analysis. Results on these artificial tones only verify wiring. Browser microphone recording needs browser permission and a secure context (localhost or HTTPS).

## Raspberry Pi 4 and monitoring

Use a 64-bit Pi OS and copy a real checkpoint from a training machine. From the repository root on the Pi:

```bash
sudo apt-get update
sudo apt-get install -y python3-venv alsa-utils
cd B200/Traffic-CV/audio
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
arecord -l
set -o pipefail
arecord -D plughw:1,0 -t raw -f S16_LE -r 48000 -c 1 | python pi_worker.py runs/best.pt --rate 48000
```

Select the ALSA device from `arecord -l`. The worker takes dedicated microphone PCM, uses two CPU threads and two queued windows, drops incoming windows under load, and writes classifications and local resource measurements to stdout. It handles failures per inference window. No persistent raw audio is written. Stop the pipeline or disable it in your service manager to turn off classification. The existing measurement process continues independently. Do not run a second reader on the existing ESP32 USB serial endpoint.

The Streamlit Device Monitoring page accepts the following environment variables (PowerShell `$env:NAME='value'`, Bash `export NAME='value'`):

| Integration | Environment variables |
| --- | --- |
| MQTT | `NOISE_MQTT_HOST`, optional `NOISE_MQTT_PORT`, `NOISE_MQTT_TOPIC` (default `kebisingan/alat1`), `NOISE_MQTT_TLS` (`1` for TLS), `NOISE_MQTT_USERNAME`, `NOISE_MQTT_PASSWORD` |
| Pi endpoint | `NOISE_PI_HOST`, optional `NOISE_PI_PORT` (default `22`). Reports TCP reachability. |
| InfluxDB 2.x | `NOISE_INFLUX_URL`, `NOISE_INFLUX_TOKEN`, `NOISE_INFLUX_ORG`, `NOISE_INFLUX_BUCKET`, optional `NOISE_INFLUX_MEASUREMENT` (default `mqtt_consumer`), `NOISE_INFLUX_FIELD` (default `leq_total_weighted_a`). Use a read-only token. |

MQTT takes a short snapshot of retained or arriving messages. With 60 s reporting, a successful connection can show zero samples. InfluxDB queries the latest 500 matching points from the last 24 h. Its measurement and field must match your Telegraf configuration. MQTT time is receipt time. The source's calibration profile and operating mode determine whether its LAeq readings are verified; the dashboard does not perform calibration. Grafana can continue reading the existing InfluxDB data.

## Repository and source audit

- `New_Software/edge.cpp` configures 48 kHz I²S input and writes 6,000 filtered float samples per 125 ms block to USB. `New_Software/hardware/frames.py` decodes the float32 samples from the 24,032-byte framed stream. This is sample access in code, and the running firmware version and timing still require device verification.
- `New_Software/main.py` is the existing serial consumer and builds the 1 s calibration and 60 s normal measurements. `services/telemetry.py` formats LAeq and `services/publisher.py` publishes MQTT. Existing Telegraf/InfluxDB/Grafana deployment is external to this classifier.
- `Software` contains the older measurement pipeline and `Hardware` contains design assets and local device configuration. Existing Traffic CV already has separate YOLO vehicle checkpoints. The relocated showcase is a visualization; it doesn't provide labeled audio or a sound classifier. No UrbanSound8K archive, microphone WAV corpus, or environmental classifier checkpoint was found in tracked repository paths.
- The smallest ESP32 integration change is on the Pi, after confirming the installed firmware matches the USB protocol: add an opt-in nonblocking tap to the existing serial reader, use a bounded queue, reset partially assembled windows after dropped frames or mode changes, and hand the float samples to `Classifier.predict(samples, 48000)`. Before enabling, establish a fixed conversion from the firmware sample units to full scale and verify continuity and clipping against recorded WAVs. No firmware change is required for the inspected sample-export protocol. No tap is added to the protected source directories in this delivery.
- Monitoring context: [Hamamcı and Doğru, real-time design and central storage](https://doi.org/10.1080/00207233.2023.2295212) and [Murphy and King, noise measurement and mapping context](https://www.sciencedirect.com/book/9780128201008/environmental-noise-pollution). UrbanSound8K is the separate classification benchmark.
