# Run B200 Traffic Monitoring

[William Anthony’s portfolio](https://wlmoi.vercel.app/) · [Open the three-minute replay](https://wlmoi.vercel.app/projects/b200/replay.html)

![CNN walkthrough using an actual reviewed traffic frame.](data/cnn-data-flow.gif)

## Run locally

Use Python 3.11. From this directory, run `python -m pip install -r requirements.txt` in a virtual environment, followed by `python -m streamlit run app.py`. The annotated MP4, review records, and pretrained weights are bundled in the `streamlit-b200` branch.

## Streamlit Community Cloud

| Setting | Value |
| --- | --- |
| Repository | `wlmoi/NoiseMonitoring` |
| Branch | `streamlit-b200` |
| Main file | `B200/Traffic-CV/dashboard/app.py` |
| Python | `3.11` |

The app reads its bundled replay by default. Set `B200_REPLAY_VIDEO` only to substitute a direct HTTPS video URL. Set `B200_LIVE_URL` only when there is an authorized HTTPS feed to display. It is not needed for replay, review data, or photo inference.

See the [repository README](../../../README.md) for the architecture, dataset, and clip evidence.
