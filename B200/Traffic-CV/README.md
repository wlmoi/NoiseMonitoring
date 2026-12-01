# B200 — Sistem Pemantau Lalu Lintas Real-Time YOLO11
### Proyek Rekayasa: Monitoring Kebisingan dan Lalu Lintas (B200)

B200 Traffic Live mendeteksi dan melacak kendaraan dengan Ultralytics YOLO11 dan ByteTrack. Pipeline mendukung penghitungan garis virtual, kecepatan dengan kalibrasi lokasi, dan data interval 60 detik. Pengukuran kebisingan LAeq dapat digabungkan bila pengukuran dan intervalnya tersedia.

---

## 1. Daftar Isi
- [1. Fitur Utama Sistem](#1-fitur-utama-sistem)
- [2. Struktur Direktori Proyek (Modular Architecture)](#2-struktur-direktori-proyek-modular-architecture)
- [3. AI architecture and data flow](#3-ai-architecture-and-data-flow)
- [4. Riset & Analisis Arsitektur Paling Optimal (SOTA)](#4-riset--analisis-arsitektur-paling-optimal-sota)
- [5. Panduan Pelatihan Ulang Model (Custom Re-Training Workflow)](#5-panduan-pelatihan-ulang-model-custom-re-training-workflow)
- [6. Dashboard kamera langsung dan deployment Raspberry Pi 3 B](#6-dashboard-kamera-langsung-dan-deployment-raspberry-pi-3-b)
- [8. Verifikasi & Pengujian Otomatis (29 Tests)](#8-verifikasi--pengujian-otomatis-29-tests)

---

## 1. Fitur Utama Sistem

1. **Skema 4 Kelas Kendaraan B200:** Bobot COCO bawaan membedakan motor, mobil, dan kendaraan berat. Kelas van terpisah membutuhkan bobot B200 kustom.
   - `0: motorcycle` (Sepeda motor dan kendaraan roda dua bermotor)
   - `1: car` (Mobil penumpang pribadi, sedan, hatchback, SUV)
   - `2: van` (Kendaraan komersial ringan tertutup / minibus / blind van)
   - `3: heavy_vehicle` (Bus, truk kargo, truk tangki, kendaraan berat lainnya)
2. **Pelacakan Multi-Objek ByteTrack:**
   - Asosiasi objek berurutan dengan pelacakan *track ID* persisten.
   - Dilengkapi stabilisasi klasifikasi berbasis voting terbobot keyakinan (*confidence-weighted class voting*).
3. **Penghitungan Tanpa Duplikasi (*Directional Virtual Line Crossing*):**
   - Menguji perpotongan titik kontak tanah (*ground anchor*) kendaraan terhadap garis virtual.
   - Filter arah gerak (`top_to_bottom`, `bottom_to_top`, `both`).
   - Mencegah event berulang untuk pasangan `(track_id, line_id)`. Pergantian ID masih dapat menyebabkan hitung ganda.
4. **Estimasi Kecepatan Geometri Jalan Terkalibrasi:**
   - Transformasi koordinat piksel perspektif ke koordinat fisik meter via **Planar Homography $3 \times 3$**.
   - Formula kecepatan fisik $v = \frac{d}{\Delta t} \times 3.6$ km/h dengan pemulusan rata-rata bergerak (*moving average*).
   - Penolakan anomali diskontinuitas pelacakan dan kecepatan tidak wajar ($< 1$ km/h atau $> 150$ km/h).
   - Menandai kecepatan sebagai `null` secara transparan jika kamera belum terkalibrasi (anti-fabrikasi data).
5. **Agregasi Terstruktur 60 Detik:**
   - Menghasilkan payload data JSON standar setiap 60 detik pada interval setengah terbuka $[t_{\text{start}}, t_{\text{end}})$.
   - Kompatibel dengan fusi tingkat node untuk sensor kebisingan lingkungan `LAeq_60s_dBA`.
   - Modul penerbitan telemetri opsional via protokol MQTT.

---

## 2. Struktur Direktori Proyek (Modular Architecture)

Proyek ini dibangun secara modular agar memisahkan antara akuisisi, inferensi, pelacakan, kalibrasi, evaluasi, dan penyajian:

```text
Traffic-CV/
├── configs/                # Konfigurasi deklaratif YAML
│   ├── model.yaml          # Konfigurasi detektor YOLO11s & parameter training
│   ├── camera.yaml         # Konfigurasi capture 1280x720 RGB8 & buffer queue
│   ├── tracker.yaml        # Konfigurasi ByteTrack & class voting
│   ├── bytetrack.yaml      # File tracker standar Ultralytics
│   ├── counting.yaml       # Koordinat garis hitung virtual & arah gerak
│   └── calibration.yaml    # Matriks homografi terkalibrasi (Error: 0.00 px)
├── dataset/                # Direktori dataset pelatihan kustom 4 kelas
│   ├── images/train/, val/, test/
│   ├── labels/train/, val/, test/
│   └── data.yaml           # Deskriptor 4 kelas B200 (YOLO format)
├── models/                 # Bobot model neural network
│   ├── yolo11s.pt          # Bobot primer YOLO11s (19.3 MB, 9.4M param)
│   └── yolo11n.pt          # Bobot alternatif ringan YOLO11n (5.6 MB, 2.6M param)
├── src/                    # Kode sumber modular inti (Pure Python 3.11)
│   ├── capture/            # VideoCapture thread-safe dengan bounded queue
│   ├── detection/          # VehicleDetector YOLO11s wrapper & class remapping
│   ├── tracking/           # VehicleTracker ByteTrack dengan voting kelas terbobot
│   ├── counting/           # VehicleCounter garis virtual & pencegahan duplikasi
│   ├── calibration/        # Calibrator transformasi homografi citra-ke-meter
│   ├── speed/              # SpeedEstimator perpindahan fisik & filter anomali
│   ├── aggregation/        # TrafficAggregator record 60s & fusi LAeq_60s_dBA
│   ├── integration/        # MQTTPublisher telemetri asinkron
│   ├── evaluation/         # Suite metrik Macro-F1, WAPE, MAE & Benchmark
│   ├── visualization/      # TrafficRenderer visualisasi OpenCV & panel supervisor
│   └── pipeline.py         # Orkestrator pipeline end-to-end lengkap
├── tests/                  # 29 pengujian unit & integrasi lengkap (100% PASS)
├── scripts/                # Script utilitas siap pakai
│   ├── verify_baseline.py  # Script verifikasi inisialisasi awal YOLO11s
│   ├── calibrate.py        # Script kalibrasi homografi geometri jalan
│   ├── benchmark.py        # Script pengujian throughput nyata (YOLO11s vs YOLO11n)
│   ├── review_clip.py      # Verifikasi rekaman nyata dengan CSV dan snapshot
   ├── demo.py             # Utilitas diagnostik lama
│   ├── run_tests.py        # Test runner otomatis dengan matriks ketertelusuran
│   └── train.py            # Pipeline training dan fine-tuning 4 kelas B200
├── artifacts/              # Hasil keluaran evaluasi dan rekaman
│   ├── baseline_check.json # Laporan verifikasi inisialisasi awal
│   ├── benchmark_report.json # Hasil pengukuran latensi & throughput nyata
│   ├── demo_output.mp4     # Rekaman video hasil demonstrasi visual
│   ├── demo_screenshot.png # Tangkapan layar demonstrasi visual
│   └── records/            # Buffer rekaman JSON agregasi 60 detik
├── docs/                   # Laporan dan dokumentasi rekayasa lengkap
│   ├── ARCHITECTURE.md     # Arsitektur sistem dan diagram data flow
│   ├── ALGORITHM_EXPLANATION.md # Penjelasan ilmiah 6 tahap algoritma
│   ├── DATASET_PROVENANCE.md # Kebijakan anotasi & penanganan kelas van
│   ├── CAMERA_CALIBRATION.md # Model matematika homografi & panduan kalibrasi
│   ├── B200_TRACEABILITY.md # Matriks ketertelusuran persyaratan CV-01 s/d CV-10
│   ├── MODEL_COMPARISON.md  # Analisis komparatif kinerja YOLO11s vs YOLO11n
│   └── B200_VERIFICATION_REPORT.md # Laporan komprehensif verifikasi rekayasa
├── app.py                  # Dashboard kamera live (HTTP/MJPEG)
├── requirements.txt        # Dependensi Python teruji
└── pyproject.toml          # Metadata paket proyek
```

---

## 3. AI architecture and data flow

B200 Traffic Live detects vehicles from pixels. A YOLO11n checkpoint predicts boxes and vehicle classes on the laptop. ByteTrack links observations over time, and the counting rules turn eligible tracks into traffic events.

```mermaid
flowchart LR
    A[Laptop webcam] --> D[OpenCV BGR frame]
    B[Pi USB camera] --> C[MJPEG over SSH]
    C --> D
    D --> E[Latest frame and capture timestamp]
    E --> F[YOLO11n boxes and class scores]
    F --> G[ByteTrack IDs and vehicle class mapping]
    G --> H[Labeled preview and active vehicle counts]
    G --> I[Directional line crossings]
    G --> J[Speed with site calibration]
    I --> K[60-second traffic JSON]
    J --> K
    L[Optional matching LAeq measurement] --> K
```

### 3.1. Capture and preprocess frames

On Windows, [`camera_agent.py`](camera_agent.py) uses OpenCV with DirectShow or Media Foundation. A Pi captures frames from a USB camera with V4L2 and sends MJPEG through an SSH tunnel. The laptop decodes that stream with OpenCV. Raspberry Pi does capture and video encoding in this setup. Inference and tracking run on the laptop.

Each live frame is a BGR `uint8` image shaped `height × width × 3`, with a sequence number and a capture timestamp. The capture thread keeps one latest frame. If inference falls behind, it skips older frames instead of building a queue. The dashboard reports this as skipped frames. The live route passes OpenCV BGR frames straight to Ultralytics. Ultralytics fits the frame to the inference size while preserving aspect ratio, converts BGR to RGB, rearranges the axes, and scales pixel values from `0–255` to `0–1`. Feed a replay frame in the same BGR format so that channel conversion happens once.

### 3.2. Detect vehicles with YOLO11n

[`app.py`](app.py) defaults to `models/yolo11n.pt`, an Ultralytics model trained on COCO, with `imgsz=320` and a detector confidence threshold of `0.35`. The backbone uses convolutional blocks to extract image features. Its C3k2 blocks combine local features, SPPF gathers context across receptive fields, and C2PSA uses attention on part of the feature channels. The neck combines finer and coarser feature maps. The detection head uses three scales (strides 8, 16, and 32) to predict boxes and class scores for objects at different apparent sizes. Ultralytics filters low confidence predictions and suppresses overlapping duplicates before tracking.

[`TrafficPipeline`](src/pipeline.py) loads and validates the model through [`VehicleDetector`](src/detection/detector.py), then shares it with [`VehicleTracker`](src/tracking/tracker.py). The tracker calls `model.track(..., persist=True)` once per processed frame. The returned boxes are in pixels of the original decoded frame. The bundled model maps the following COCO labels to B200 outputs:

| COCO labels | B200 output |
| --- | --- |
| `motorcycle` (3) | `motorcycle` |
| `car` (2) | `car` |
| `bus` (5), `truck` (7) | `heavy_vehicle` |
| Other COCO labels | Omitted from B200 vehicle output |

The bundled checkpoint has no separate `van` class. The live page shows a dash for that class. A checkpoint fine-tuned with the four B200 class names can expose `van`. Inference at 320 is a speed choice. Compare 416 or 512 on representative footage if small or distant vehicles are being missed.

### 3.3. Track and stabilize vehicle labels

ByteTrack associates boxes with existing tracks from earlier frames using predicted motion and box overlap. It gives an associated vehicle a session-local track ID, such as `car #12`. The tracker can associate lower confidence detections only when they passed the YOLO confidence cutoff. The B200 wrapper keeps up to 30 recent `(class_id, confidence)` observations per track. After at least three observations it chooses the class with the highest sum of confidence scores. The anchor for counting and speed is the midpoint of the bottom edge of the box, `((x1 + x2) / 2, y2)`.

Track IDs can change after an occlusion or a scene cut. A unique track ID count measures tracker output. It does not establish the number of distinct physical vehicles. For observed model confidence, use `Track.class_history[-1][1]` for the latest observation. `PipelineResult.detections` reconstructs boxes from accepted tracks with a placeholder confidence of `1.0`.

### 3.4. Count crossings and estimate speed only with a matching calibration

[`VehicleCounter`](src/counting/counter.py) checks whether a track's anchor crossed a configured line in the required direction after the minimum track length. [`configs/counting.yaml`](configs/counting.yaml) defaults to a horizontal line at 50% of image height, `top_to_bottom`, and a minimum of five observations. A `(track_id, line_id)` pair can generate one crossing in the session. A different camera angle or travel direction can require a different line. The live dashboard's per-class cards count active tracks in the latest frame. A vehicle can appear on the card across many frames and generate at most one crossing for each line under the same track ID.

[`SpeedEstimator`](src/speed/estimator.py) projects anchor coordinates into road-plane meters using a camera homography, then divides displacement by elapsed time and multiplies by 3.6 to get km/h. A valid site measurement requires surveyed road points, a matching fixed camera view and frame geometry, and reliable timestamps. The checked-in [`calibration.yaml`](configs/calibration.yaml) describes a 1280×720 reference geometry and cannot establish trustworthy speeds on a different camera or an arbitrary online clip.

### 3.5. Serve the preview and record events

[`app.py`](app.py) draws the class and track ID onto the processed frame and encodes it as JPEG. [`live.html`](live.html) displays `/stream` and polls `/status` for received FPS, processed FPS, skipped frames, latest-frame active tracks, and the time spent in the combined detection/tracking call. The camera can supply frames even when the view is covered. When successive frames are nearly black, the page flags the image and hides active counts until a usable image returns.

[`TrafficAggregator`](src/aggregation/aggregator.py) groups crossing events and valid speed samples into 60-second records. A completed interval is written under `artifacts/records` when processing reaches the next interval. `laeq_60s_dba` is an optional independently measured sound level for the matching interval. Traffic Live does not read audio or supply that value, and MQTT is disabled in the dashboard's pipeline. Live frame time is a host monotonic clock, so exported interval labels need a wall-clock anchor before use as UTC data or joining with noise records.

### 3.6. Verify detection on a clip

The clip reviewer and its optional annotated snapshots let you inspect actual boxes and IDs at known video times. Distinguish source FPS, wall-clock inference throughput, frames with tracks, unique track IDs, and directional crossing events. A replay with boxes shows that the model processed the footage. To measure accuracy, compare a labeled sample of frames and manually verified crossings with the corresponding model output. Include distant objects, occlusion, shadows, and periods when the scene is empty. Check missed vehicles, false detections, and ID switches before treating model counts as observed traffic totals.

Run a three-minute review from the Traffic CV directory with the [Windows setup](LIVE-SETUP.md) environment active:

```powershell
python scripts/review_clip.py 'D:\path\to\traffic.mp4' --seconds 180 --sample-fps 8 --snapshots-every 20 --output artifacts/clip-review
```

Use `--start 60` for a later segment, omit `--sample-fps` to process every decoded frame, and use a new output directory for each run. Pass a local video file. `--source-reference` can optionally attach the original link for provenance. The reviewer uses the same model, confidence threshold, BGR preprocessing and persistent tracker as Traffic Live. The offline run does not write live monitoring records or publish MQTT.

`summary.json` records the frame coverage and run settings. `frames.csv` lists video time, frame number, active track count and latency. `tracks.csv` lists the box, track ID, voted class, and latest observed model score for each tracked object. Add `--snapshots-every 20` for local reference images with the same overlays shown in Traffic Live. The throughput in this report is offline wall-clock throughput. The sampling target describes how many video frames per second are evaluated and can be lower than the clip's native FPS.

To verify detection in a browser, start the replay with the same video file and review directory.

```powershell
python scripts/replay_server.py 'D:\path\to\traffic.mp4' artifacts/clip-review --open
```

Open http://127.0.0.1:8767/ to seek, step through analyzed frames, and toggle the saved model boxes. The replay checks that the file matches the review checksum.

### 3.7. Results on the Indonesian street clip

Reviewed the opening 00:00–03:00 of [ZESN4 Ambience’s Indonesian street recording](https://www.youtube.com/watch?v=esF3NYmIg5g). The video is 1280 × 720 at 30 FPS. YOLO11n ran on the laptop CPU at `imgsz=320`, with the live profile's `0.35` model confidence threshold and ByteTrack settings. The test sampled 8 FPS, analyzing 1,440 frames through 179.900 s.

- **Vehicle tracks** appeared in **1,418/1,440 frames** (98.5%). The tracker produced **172 distinct IDs** by last voted class (107 motorcycle, 26 car, 39 heavy vehicle). Of these, 155 IDs appeared on two or more analyzed frames. An ID can split after occlusion. IDs and repeated boxes do not count actual road traffic or measure accuracy.
- **Visual spot check** at 01:00 showed boxes on two moving scooters (`#107`, `#108`). The parked purple scooter kept ID `#4` in the checked frames at 00:20, 00:40, and 01:00. Several distant or overlapping scooters lacked separate boxes. Some angkot/minivans were reported as `heavy_vehicle`; the COCO checkpoint has no dedicated van class.
- **Timing** for the combined detection and tracking call was 68.5 ms median and 89.4 ms at the 95th percentile on the test CPU. The offline end-to-end processing throughput was 5.3 analyzed FPS, including media decode and report output. That captures neither camera FPS nor Raspberry Pi live throughput.
- **Accuracy remains unmeasured.** Use labeled frames and identity or crossing annotations to compare missed vehicles, false detections, and ID switches. The clip report contains neither site speeds nor LAeq.

---

## 4. Riset & Analisis Arsitektur Paling Optimal (SOTA)

Dalam perancangan sistem B200, kami melakukan kajian perbandingan arsitektur untuk memilih komponen perangkat lunak yang paling optimal:

### A. Mengapa Ultralytics YOLO11? (Dibandingkan YOLOv8 dan YOLOv10)
1. **Efisiensi Parameter & Akurasi:** YOLO11 (arsitektur September 2024) memperkenalkan blok **C3k2** dan modul atensi spasial **C2PSA** (*Cross Stage Partial with Pointwise Spatial Attention*). Model ini mencapai mAP lebih tinggi dengan parameter $\sim 22\%$ lebih sedikit dibandingkan YOLOv8.
2. **Fleksibilitas Varian:** Checkpoint **YOLO11s** (9.4M parameter) memberikan akurasi tinggi untuk laptop/server, sedangkan **YOLO11n** (2.6M parameter) sangat optimal untuk perangkat komputasi tepi (*edge device*).

### B. Mengapa ByteTrack? (Dibandingkan DeepSORT dan BoT-SORT)
1. **Kecepatan Komputasi Tinggi:** DeepSORT memerlukan ekstraksi fitur Re-ID berbasis neural network untuk setiap deteksi yang memakan beban komputasi besar ($> 40$ ms di CPU).
2. **Asosiasi Deteksi Skor Rendah:** ByteTrack mengasosiasikan deteksi berkeyakinan tinggi dan rendah (*low-score detection association*). Pada video jalan raya di mana kendaraan sering mengalami oklusi sebagian atau kabur akibat gerak cepat, ByteTrack mempertahankan ID kendaraan tanpa terputus dengan waktu komputasi hanya $\sim 3 - 6$ ms di CPU.

### C. Mengapa Planar Homography? (Dibandingkan Rasio Statis atau 3D Pinhole)
1. Rasio piksel konstan ($1 \text{ px} = k \text{ m}$) gagal total pada kamera perspektif karena efek pemendekan perspektif (*perspective foreshortening*).
2. Model Pinhole 3D penuh memerlukan parameter intrinsik lensa (matriks fokal, titik utama) dan sudut ekstrinsik 6-DoF yang sulit diukur di tiang jalan.
3. **Planar Homography $3 \times 3$** hanya memerlukan penandaan 4 titik jalan terukur di lapangan (misal panjang lajur 20m dan lebar lajur 7m), memberikan akurasi tinggi dengan kesalahan reproyeksi $< 1$ piksel.

---

## 5. Panduan Pelatihan Ulang Model (Custom Re-Training Workflow)

Jika Anda ingin melatih model dengan dataset rekaman lapangan lokal agar pemisahan kelas **van** dan **car** mencapai akurasi tertinggi:

### Langkah 1: Persiapan Dataset
Siapkan dataset dalam struktur standar YOLO:
```text
dataset/
├── data.yaml
├── images/
│   ├── train/     # Citra latih (.jpg / .png)
│   ├── val/       # Citra validasi
│   └── test/      # Citra uji mandiri
└── labels/
    ├── train/     # Anotasi teks YOLO (.txt)
    ├── val/
    └── test/
```

Isi file `dataset/data.yaml`:
```yaml
path: dataset
train: images/train
val: images/val
test: images/test
nc: 4
names:
  0: motorcycle
  1: car
  2: van
  3: heavy_vehicle
```

Format file label per baris:
`<class_id> <center_x> <center_y> <width> <height>` (Koordinat dinormalisasi dalam rentang 0.0 s/d 1.0).

### Langkah 2: Jalankan Skrip Pelatihan
Gunakan skrip pelatihan terintegrasi [`scripts/train.py`](file:///d:/NoiseMonitoring/NoiseMonitoring/B200/Traffic-CV/scripts/train.py):
```powershell
# Fine-tuning model YOLO11s (100 epoch, batch 16):
python scripts/train.py --config configs/model.yaml

# Atau fine-tuning model ringan YOLO11n:
python scripts/train.py --model models/yolo11n.pt --config configs/model.yaml
```

Hasil bobot terbaik akan tersimpan di:

`artifacts/training/yolo11s_b200/weights/best.pt`.

---

## 6. Dashboard kamera langsung dan deployment Raspberry Pi 3 B

Ikuti [B200 Traffic Live Setup](LIVE-SETUP.md) untuk uji webcam Windows dan deploy agen kamera ke Pi melalui SSH. Dashboard menunjukkan FPS masuk, FPS deteksi, latensi, dan kendaraan terlacak dari kamera fisik.

---

## 8. Verifikasi & Pengujian Otomatis (29 Tests)

Seluruh komponen sistem diverifikasi melalui pengujian otomatis unit dan integrasi. Jalankan skrip penguji:
```powershell
python scripts/run_tests.py
```

### Hasil Matriks Ketertelusuran Persyaratan B200:
```text
============================================================
B200 REQUIREMENT TEST MAPPING
============================================================
[PASS] CV-01   | 4 Vehicle Classes Mapping                | tests/test_label_mapping.py
[PASS] CV-02   | Macro-F1 & Confusion Matrix              | tests/test_metrics.py
[PASS] CV-03   | RGB8 1280x720 Capture                    | tests/test_e2e_latency.py
[PASS] CV-04   | Real-Time Pipeline Latency               | tests/test_e2e_latency.py
[PASS] CV-05   | Vehicle Counting & Duplicate Rejection   | tests/test_counting.py
[PASS] CV-06   | WAPE 10 Periods Evaluation               | tests/test_metrics.py
[PASS] CV-07   | Speed Estimation & Unit Conversion       | tests/test_calibration.py
[PASS] CV-08   | Speed Validation Protocol (>=30 samples) | tests/test_metrics.py
[PASS] CV-09   | Speed Range & Rejection                  | tests/test_calibration.py
[PASS] CV-10   | 60-Second JSON Aggregation & Fusion      | tests/test_aggregation.py
[PASS] CV-SEC  | Privacy & Telemetry Isolation            | tests/test_infrastructure.py
============================================================
29 passed in 0.46s (100% Pass Rate)
```

---

## 9. Lisensi
- **Ultralytics YOLO11:** Dilisensikan di bawah AGPL-3.0 / Enterprise oleh Ultralytics Inc.
- **Modul B200:** Dikembangkan khusus untuk proyek **B200 — Monitoring Kebisingan dan Lalu Lintas**.
