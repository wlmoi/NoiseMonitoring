<div align="center">

# B200 Traffic Monitoring

**From street footage to vehicle detections you can verify.**

Built by [William Anthony](https://wlmoi.vercel.app/). Powered by **YOLO11n**, **ByteTrack**, **OpenCV**, and **Streamlit**.

[**Watch the annotated replay**](https://wlmoi.vercel.app/projects/b200/replay.html) · [**Visit my portfolio**](https://wlmoi.vercel.app/#work) · [**Run the dashboard**](B200/Traffic-CV/dashboard/README.md)

</div>

![Five-stage diagram using a real traffic frame: capture, input preparation, illustrative edges, YOLO boxes, and ByteTrack IDs.](B200/Traffic-CV/dashboard/data/cnn-data-flow.gif)

## What you can verify

| Reviewed clip | Model output | What to look for |
| --- | --- | --- |
| 00:00–03:00 of Indonesian street footage | **1,440** analyzed frames at 8 FPS | Jump to **01:00** to see two moving scooters and one parked scooter. |
| Same YOLO11n and ByteTrack route as Traffic Live | **1,418** frames with vehicle tracks; **172** distinct tracking IDs | Compare boxes against the scene. Some distant or overlapping scooters have no box. |

The counts describe model output. IDs may split after occlusion. They do not quantify traffic volume or detection accuracy. The clip has no frame-by-frame ground truth.

## How the image becomes an output

| Step | What happens | Output |
| --- | --- | --- |
| Capture | OpenCV decodes each selected video frame into pixels. | Source frame and video timestamp |
| Prepare | Letterbox while preserving aspect ratio, convert BGR to RGB, and scale pixel values. | Model input tensor |
| Extract features | A CNN applies learned filters. Earlier layers respond to local patterns; deeper features combine them. | Feature maps at multiple resolutions |
| Detect | The YOLO11n neck joins features across scales. Its head predicts classes and bounding boxes. | Vehicle boxes and scores |
| Track | ByteTrack associates boxes over time. | Track IDs and a replay you can inspect |

The GIF's edge view illustrates the idea behind local filters. It is not a dump of YOLO's internal feature maps. The final boxes and IDs come from real model output at **01:00**.

<details>
<summary>See the annotated frame at 01:00</summary>

![Actual traffic frame at one minute with three labeled motorcycle tracks.](B200/Traffic-CV/dashboard/data/cnn-example.jpg)

</details>

## Dashboard and deployment

Go to [the Streamlit app folder](B200/Traffic-CV/dashboard) for installation and [deployment instructions](B200/Traffic-CV/dashboard/README.md). The dashboard provides an annotated replay, downloadable per-frame records, fresh YOLO inference on an uploaded photo or browser snapshot, and the CNN explanation above. The browser replay in the portfolio uses saved model outputs and can open without a device connection.

| Resource | Purpose |
| --- | --- |
| [`dashboard/app.py`](B200/Traffic-CV/dashboard/app.py) | Streamlit entry point |
| [`data/summary.json`](B200/Traffic-CV/dashboard/data/summary.json) | Settings and measured run summary |
| [`data/frames.csv`](B200/Traffic-CV/dashboard/data/frames.csv) and [`data/tracks.csv`](B200/Traffic-CV/dashboard/data/tracks.csv) | Video timestamps, boxes, scores, and IDs |
| [`models/yolo11n.pt`](B200/Traffic-CV/models/yolo11n.pt) | Pretrained object detector |

## Training data and references

- **Model:** official [Ultralytics YOLO11n](https://docs.ultralytics.com/models/yolo11) with [MS COCO](https://arxiv.org/abs/1405.0312) weights. This project uses the COCO car, motorcycle, bus, and truck classes. It has not fine-tuned a separate van class.
- **Tracker:** [ByteTrack, Zhang et al., ECCV 2022](https://www.ecva.net/papers/eccv_2022/papers_ECCV/html/315_ECCV_2022_paper.php).
- **Review footage:** [ZESN4 Ambience on YouTube](https://www.youtube.com/watch?v=esF3NYmIg5g). It is a test clip, separate from the model's training dataset.
- **Original project:** [SUARA noise-monitoring README](https://github.com/wlmoi/NoiseMonitoring/blob/main/README.md).
