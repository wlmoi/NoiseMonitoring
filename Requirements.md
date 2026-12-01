# Python requirements

The repository contains several independent Python applications. Install the
requirements file for the application you are running rather than combining
these manifests into one environment. The packages below are third-party
libraries imported by the Python source; Python's standard library and modules
under the project itself do not need separate installation.

## Noise monitoring

| Python code | Install from | Libraries and purpose |
| --- | --- | --- |
| `New_Software/` | `New_Software/requirements.txt` | `numpy` for audio arrays and acoustics; `scipy` for signal processing; `matplotlib` for plots; `pyserial` for USB/UART devices (`serial` import); `paho-mqtt` for MQTT publishing; `pynmea2` for GPS NMEA parsing (GPS can be disabled without it). |
| `Software/` | Use the matching libraries from `New_Software/requirements.txt` | The legacy scripts use `numpy`, `scipy`, `matplotlib`, `pyserial`, and `paho-mqtt`; GPS code also uses optional `pynmea2`. |
| `ESP32/legacy_reference/New_Software/` | `ESP32/legacy_reference/New_Software/requirements.txt` | The archived reference copy uses the same runtime libraries as `New_Software/`. |
| `B200/Traffic-CV/streamlit_app.py` | `B200/Traffic-CV/requirements.txt` | `streamlit` renders the project's web interface. |

`New_Software/requirements-dev.txt` includes the runtime manifest and `ruff`
for linting.

## B200 traffic monitoring

| Python code | Install from | Libraries and purpose |
| --- | --- | --- |
| `B200/Traffic-CV/` | `B200/Traffic-CV/requirements.txt` | `ultralytics`, `torch`, and `torchvision` for YOLO detection; `opencv-python` for image/video processing; `numpy` for arrays; `scipy` for signal processing; `PyYAML` for configuration; `pydantic` for data validation; `rich` for terminal output; `matplotlib` for plots; `pandas` for tabular data; `tqdm` for progress; `supervision` and `lap` for tracking; `paho-mqtt` for MQTT; `Pillow` for image handling; `streamlit` for its showcase app; `psutil` for optional benchmark resource statistics. `pytest` and `pytest-cov` support tests. |
| Live traffic pipeline | `B200/Traffic-CV/requirements-live.txt` | `numpy`, `opencv-python`, `ultralytics`, `scipy`, `PyYAML`, `paho-mqtt`, and `lap` for live capture, inference, signal processing, configuration, publishing, and tracking. |
| Audio monitoring and model tools | `B200/Traffic-CV/audio/requirements.txt` | `numpy` and `scipy` for audio processing; `torch` for the audio model and training; `psutil` for process/system monitoring; `streamlit` for its app; `pandas` for results; `paho-mqtt` for publishing; `influxdb-client` for InfluxDB; `pytest` for tests. |
| `B200/Traffic-CV/dashboard/` | `B200/Traffic-CV/dashboard/requirements.txt` | `streamlit` for the app; `numpy` for arrays; `ultralytics-opencv-headless` for the `cv2` image/video API without GUI dependencies; `onnxruntime` for ONNX inference; `Pillow` for image processing; `ai-edge-litert` for the YAMNet TensorFlow Lite model; `imageio-ffmpeg` to provide FFmpeg for clip audio decoding; and the conditional CPU `torch`/`torchvision` wheels pinned for Linux x86_64 Python 3.11. |
| `Matlab/tools/` | `Matlab/requirements.txt` | `numpy`, `scipy`, and `matplotlib` for numerical/audio validation and plots. |
| `ESP32/tools/` and `ESP32/verification/` | No unified Python manifest | `numpy` and `scipy` for signal/reference tools; `opencv-python` (`cv2`) for vision-training tools. Firmware dependencies are managed by ESP-IDF, not pip. |
| `ESP32/suara_mic_monitor.py` | No dedicated manifest | `websockets` for the live ESP32 monitor. |
| `B200/Traffic-CV/pi/` | `B200/Traffic-CV/pi/install.sh` | The installer supplies `python3-opencv` and `python3-picamera2` from Raspberry Pi OS packages; it installs `numpy` and `onnxruntime` in its virtual environment. `Picamera2` is optional at runtime when using a USB camera. |

The standard OpenCV wheels (`opencv-python` or `opencv-python-headless`) and
`ultralytics-opencv-headless` all provide the `cv2` import. Do not install
multiple OpenCV distributions into the same environment.

## Import names and package names

Some Python import names differ from the package names installed by pip:

| Import in Python | Package |
| --- | --- |
| `cv2` | `opencv-python`, `opencv-python-headless`, or `ultralytics-opencv-headless` |
| `serial` | `pyserial` |
| `yaml` | `PyYAML` |
| `PIL` | `Pillow` |
| `paho.mqtt` | `paho-mqtt` |
| `ai_edge_litert` | `ai-edge-litert` |
| `imageio_ffmpeg` | `imageio-ffmpeg` |
| `websockets` | `websockets` |
| `picamera2` | Raspberry Pi OS package `python3-picamera2` |
