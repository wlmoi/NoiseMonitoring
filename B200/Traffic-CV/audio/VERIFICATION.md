# Verification report

The audio pipeline was verified on Windows with Python 3.11.9, PyTorch 2.15.0 CPU, NumPy 2.2.6 and Streamlit 1.66.1. The smoke run used 18 generated WAVs, with six examples per split. The checkpoint and report were generated in a temporary workspace and are excluded from the repository.

| Check | Outcome |
| --- | --- |
| `python -m pytest` from `B200/Traffic-CV/audio` | 6 passed. Covers WAV decoding, resampling, feature dimensions, class/fold mapping, missing data, group leakage, weight updates, checkpoint reload, rejection, report export, Pi worker input, unconfigured telemetry, and five Streamlit pages including WAV inference. |
| Synthetic preparation → two CPU epochs → checkpoint → CLI evaluation → CLI inference | Passed. The inspected example was below the configured confidence threshold and returned `Unknown / Uncertain` with two probabilities. No benchmark accuracy is reported. |
| `python train.py --help` and `python evaluate.py --help` | Both commands display their CLI options. |
| `python -m streamlit run app.py` | Local server health endpoint returned HTTP 200. |
| Existing `B200/Traffic-CV/tests` after relocation | 30 passed. |
| Protected paths | Git found no staged, unstaged or untracked changes under `Hardware`, `Software` or `New_Software`. |

The first verification attempt hit an incompatible global NumPy/PyArrow pair and Windows temp-directory permissions. The successful run used NumPy 2.2.6 in an isolated dependency directory and an explicit writable pytest temp path. The install instructions create a dedicated virtual environment and require NumPy 2 or newer.

UrbanSound8K and a labeled microphone corpus were unavailable locally. The real benchmark, the ten-fold training run, production checkpoint, and microphone-domain accuracy remain pending. The ESP32 USB stream and 1 s/60 s modes were inspected in code. Physical timing, browser microphone permissions, Pi latency/RSS, GPU training, and live MQTT/InfluxDB/Grafana have not been verified against deployed devices or services. The published evaluation reports latency including WAV decode and process RSS sampled after predictions on the evaluation machine. These values do not establish Pi performance.
