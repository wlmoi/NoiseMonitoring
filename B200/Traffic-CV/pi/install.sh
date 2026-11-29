#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ "$(dpkg --print-architecture)" != arm64 ]] || ! /usr/bin/python3 -c 'import sys; sys.exit(sys.version_info[:2] != (3, 11))'; then
    echo 'Gunakan Raspberry Pi OS Bookworm 64-bit dengan Python 3.11.' >&2
    exit 1
fi
dest=/opt/b200-vision
sudo apt-get update
sudo apt-get install -y --no-install-recommends python3-venv python3-opencv python3-picamera2
sudo install -d "$dest"/{models,dashboard,pi}
sudo install -m 0644 dashboard/vision.py "$dest/dashboard/"
sudo install -m 0644 models/yolo11n.onnx "$dest/models/"
sudo install -m 0644 pi/camera.py "$dest/pi/"
sudo /usr/bin/python3 -m venv --system-site-packages "$dest/venv"
sudo "$dest/venv/bin/python" -m pip install --only-binary=:all: 'numpy<2' 'onnxruntime==1.20.1'
# Check the installed CPU runtime and model before enabling the boot service.
(cd "$dest/dashboard" && "$dest/venv/bin/python" -c 'from vision import Detector; import numpy as np; Detector().predict(np.zeros((480,640,3),dtype=np.uint8))')
sudo install -m 0644 pi/b200-vision.service /etc/systemd/system/b200-vision.service
sudo systemctl daemon-reload
sudo systemctl enable b200-vision.service
sudo systemctl restart b200-vision.service
sudo systemctl --no-pager status b200-vision.service
