# Arsitektur Sistem — B200 Traffic Computer Vision

## 1. Ikhtisar Sistem

Subsistem Computer Vision B200 merupakan bagian integral dari proyek rekayasa **B200 — Monitoring Kebisingan dan Lalu Lintas**. Sistem ini bertugas melakukan akuisisi video jalan raya secara langsung, mendeteksi dan melacak kendaraan dalam 4 kelas B200, menghitung volume lalu lintas tanpa duplikasi, mengestimasi kecepatan kendaraan berbasis geometri jalan terkalibrasi, serta memproduksi agregasi data terstruktur setiap 60 detik untuk fusi data dengan sensor kebisingan akustik (`LAeq_60s_dBA`).

```
   ┌────────────────────────────────────────────────────────┐
   │ 1. Akuisisi Video (1280x720 RGB8 @ 30 FPS)             │
   │    VideoCapture: Kamera RTSP / USB / File MP4           │
   └───────────────────────────┬────────────────────────────┘
                               │ FramePacket
                               ▼
   ┌────────────────────────────────────────────────────────┐
   │ 2. Deteksi Objek (Ultralytics YOLO11s)                 │
   │    VehicleDetector: 4 Kelas Kendaraan B200             │
   └───────────────────────────┬────────────────────────────┘
                               │ Detections
                               ▼
   ┌────────────────────────────────────────────────────────┐
   │ 3. Multi-Object Tracking (ByteTrack)                   │
   │    VehicleTracker: Asosiasi Lintas Frame & Voting Kelas│
   └───────────────────────────┬────────────────────────────┘
                               │ Active Tracks
                               ▼
   ┌────────────────────────────────────────────────────────┐
   │ 4. Penghitungan Virtual Line Crossing                  │
   │    VehicleCounter: Segment Crossing & Arah Tempuh      │
   └───────────────────────────┬────────────────────────────┘
                               │ CrossingEvents
                               ▼
   ┌────────────────────────────────────────────────────────┐
   │ 5. Estimasi Kecepatan Terkalibrasi                    │
   │    Calibrator & SpeedEstimator: Homografi Ground-Plane │
   └───────────────────────────┬────────────────────────────┘
                               │ SpeedEstimates
                               ▼
   ┌────────────────────────────────────────────────────────┐
   │ 6. Agregasi 60 Detik & Integrasi Telemetri             │
   │    TrafficAggregator & MQTTPublisher                   │
   │    Format JSON UTF-8 + Fusi Akustik LAeq_60s_dBA       │
   └────────────────────────────────────────────────────────┘
```

---

## 2. Struktur Modul Perangkat Lunak

Arsitektur kode diimplementasikan secara modular di dalam direktori `src/`:

| Modul | File Utama | Deskripsi dan Tanggung Jawab |
|---|---|---|
| **Capture** | `src/capture/video_capture.py` | Akuisisi thread-safe dengan bounded queue (maxsize=8) dan drop-oldest policy. Mengonversi BGR ke RGB8 dan menyematkan timestamp tangkapan presisi. |
| **Detection** | `src/detection/detector.py` | Wrapper Ultralytics YOLO11s. Menjalankan inferensi deteksi, NMS, thresholding, warm-up otomatis, dan pemetaan 4 kelas B200. |
| **Tracking** | `src/tracking/tracker.py` | Multi-object tracking menggunakan algoritma ByteTrack (`bytetrack.yaml`). Menjaga track ID persisten dan voting kelas terbobot keyakinan (confidence-weighted class voting). |
| **Counting** | `src/counting/counter.py` | Deteksi penyeberangan garis virtual berarah (*directional virtual line crossing*) menggunakan ground-anchor point (tengah-bawah kotak). Mencegah duplikasi hitung. |
| **Calibration** | `src/calibration/calibrator.py` | Transformasi homografi bidang datar (ground plane) dari koordinat piksel kamera ke koordinat dunia nyata dalam meter. |
| **Speed** | `src/speed/estimator.py` | Estimasi kecepatan fisik kendaraan ($v = (d/\Delta t) \times 3.6$ km/h), pemulusan lintasan (trajectory smoothing), dan penolakan lintasan anomali/diskontinu. |
| **Aggregation**| `src/aggregation/aggregator.py` | Agregasi interval setengah terbuka $[t_{\text{start}}, t_{\text{end}})$ setiap 60 detik. Menghasilkan payload JSON standar terfusi parameter akustik. |
| **Integration**| `src/integration/mqtt_publisher.py` | Modul pengiriman telemetri melalui protokol MQTT secara asinkron dengan penanganan kegagalan graceful jika broker luring. |
| **Evaluation** | `src/evaluation/metrics.py` | Protokol evaluasi formal: Macro-F1 (one-to-one matching IoU $\ge 0.50$), WAPE 10 periode 5 menit, MAE kecepatan $\ge 30$ sampel, dan benchmark performa per stage. |
| **Visualization**| `src/visualization/renderer.py` | Rendering visualisasi lengkap mencakup bounding box, ID pelacakan, lintasan, garis hitung, sidebar metrik real-time, dan strip penjelasan alur algoritma. |

---

## 3. Model Threading dan Manajemen Antrean

Untuk menjamin latensi yang terikat dan mencegah penumpukan memori tak terbatas (*memory leak / unbounded queue*):
1. **Thread Akuisisi (Producer):** Berjalan sebagai daemon thread terpisah yang membaca frame dari kamera atau stream RTSP secepat kemampuan perangkat keras.
2. **Bounded Queue:** Antrean frame dibatasi secara ketat (`maxsize=8`). Jika thread pemrosesan lebih lambat daripada laju tangkapan, frame tertua langsung didrop (`drop_oldest` policy).
3. **Thread Pemrosesan (Consumer):** Mengambil paket frame (`FramePacket`), menjalankan pipeline inferensi deteksi hingga agregasi data.
4. **Isolasi Telemetri:** Data gambar mentah (*raw RGB image*) dan identitas pelacakan sementara (*ephemeral track ID*) tidak pernah dikirim ke modul agregasi atau telemetri rutin demi privasi dan efisiensi bandwidth.
