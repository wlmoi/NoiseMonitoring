# Run B200 Traffic Monitoring

[B200 on Streamlit](https://b200-traffic-wlmoi.streamlit.app/) · [William Anthony’s portfolio](https://wlmoi.vercel.app/) · [Open the three-minute replay](https://wlmoi.vercel.app/projects/b200/replay.html)

![CNN walkthrough using an actual reviewed traffic frame.](data/cnn-data-flow.gif)

## Run locally

Use Python 3.11. Run these commands from the dashboard directory in PowerShell.

```powershell
py -3.11 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe -m streamlit run app.py --server.address 127.0.0.1 --server.port 8513
```

The annotated MP4, road audio, review records, and pretrained weights are bundled in `main` and `streamlit-b200`.

## Streamlit Community Cloud

| Setting | Value |
| --- | --- |
| Repository | `wlmoi/NoiseMonitoring` |
| Branch | `streamlit-b200` |
| Main file | `B200/Traffic-CV/dashboard/app.py` |
| Python | `3.11` |

The app reads its bundled replay by default. Set `B200_REPLAY_VIDEO` only to substitute a direct HTTPS video URL. Set `B200_LIVE_URL` only when there is an authorized HTTPS feed to display. It is not needed for replay, review data, or photo inference.

## Three 30-second verification clips

Open **Uji 30 detik** for the annotated videos with their synchronized audio, vehicle observation counts,
sound-class scores and frame-level detection results. The source is the test split of
[MAVD-traffic v0.1.1](https://doi.org/10.5281/zenodo.4741232) by Pablo Zinemanas, Pablo Cancela and Martín Rocamora,
licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). The 30-second excerpts start at
29 s in `acevedo0103_00`, 11 s in `magallanes0308_00` and 49 s in `templete0103_00`.
Each combines frames from the original AVI with the identically named FLAC. Adaptations include resampling to
640 × 360 at 10 fps and mono AAC at 16 kHz. Each review copy adds YOLO vehicle boxes. The example photo is
from Magallanes at clip time 5 s.

Run `python evaluate_clips.py` from this directory to regenerate the annotated videos and report.
All 300 frames per file go through the same YOLO11n detector used for photos and on the Pi. The ONNX file
was exported from the bundled weights at 416 × 416, fixed shape, opset 12. Minimum confidence is 0.35.
Sound classification uses the existing YAMNet model. The clip files, model hash and observations are
recorded in `validation/results.json`.

The nine visually reviewed frames at seconds 5, 15 and 25 have provisional reference boxes in
`validation/reference.json`. Both reference and scored detections use the specified image region
(box center inside) and minimum dimensions of 32 × 20 pixels. Matching is class-aware and one-to-one
at IoU ≥ 0.50. The reported F1 pools TP, FP and FN across the selected frames. Parked vehicles recur
across frames. The reference includes cars and a bus. Motorcycle and truck recall and audio-classification
accuracy require additional labeled examples. The earlier three-minute project replay remains available.

### Photo and camera

**Uji foto** supports a bundled example, file upload or a camera snapshot. Set the threshold, run detection
and download the annotated JPEG or JSON boxes. Coordinates refer to the EXIF-corrected inference photo
at the dimensions in the export. For automatic on-device detection, follow the [Pi setup](../pi/README.md).

## Sound sources

Open **Sumber suara** and run **Analisis sumber suara** on the first three minutes of the same road recording, or upload a video that contains audio. FFmpeg extracts the first audio track as mono PCM at 16 kHz. [Google YAMNet](https://developers.google.com/edge/mediapipe/solutions/audio/audio_classifier) scores overlapping 0.975-second windows using weights trained on [AudioSet](https://research.google.com/audioset/). The chart shows the highest score for each displayed class. The timeline lists up to three candidates per window with scores of at least 0.15.

The model classifies what is audible. This recording cannot establish which tracked vehicle made a sound or its direction. Model scores are not measured sound levels. The bundled [YAMNet model version 1](https://storage.googleapis.com/mediapipe-models/audio_classifier/yamnet/float32/1/yamnet.tflite) includes its class labels.

[Traffic CV architecture and clip results](../README.md) · [Laptop and Raspberry Pi live setup](../LIVE-SETUP.md) · [Noise Monitoring repository](../../../README.md)
