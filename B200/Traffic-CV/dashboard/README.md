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

## Sound sources

Open **Sumber suara** and run **Analisis sumber suara** on the first three minutes of the same road recording, or upload a video that contains audio. FFmpeg extracts the first audio track as mono PCM at 16 kHz. [Google YAMNet](https://developers.google.com/edge/mediapipe/solutions/audio/audio_classifier) scores overlapping 0.975-second windows using weights trained on [AudioSet](https://research.google.com/audioset/). The chart shows the highest score for each displayed class. The timeline lists up to three candidates per window with scores of at least 0.15.

The model classifies what is audible. This recording cannot establish which tracked vehicle made a sound or its direction. Model scores are not measured sound levels. The bundled [YAMNet model version 1](https://storage.googleapis.com/mediapipe-models/audio_classifier/yamnet/float32/1/yamnet.tflite) includes its class labels.

[Traffic CV architecture and clip results](../README.md) · [Laptop and Raspberry Pi live setup](../LIVE-SETUP.md) · [Noise Monitoring repository](../../../README.md)
