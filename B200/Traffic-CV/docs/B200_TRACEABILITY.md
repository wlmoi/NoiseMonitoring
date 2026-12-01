# Matriks Ketertelusuran Persyaratan Rekayasa B200 (Traceability Matrix)

Dokumen ini memetakan setiap parameter persyaratan B200 ke modul implementasi kode sumber dan pengujian otomatisnya.

---

## 1. Pemetaan Persyaratan Utama (CV-01 s/d CV-10)

| ID | Parameter Rekayasa | Target Kinerja | Modul Implementasi | Uji Otomatis / Skrip | Status Verifikasi |
|---|---|---|---|---|---|
| **CV-01** | Kelas Kendaraan | Tepat 4 kelas: motorcycle, car, van, heavy_vehicle | `src/detection/detector.py` | `tests/test_label_mapping.py` | **PASS** (Terverifikasi dalam kode dan unit test) |
| **CV-02** | Macro-F1 Klasifikasi | $\ge 0.85$ (Target Peningkatan) / $\ge 0.75$ (Baseline Formal B200) | `src/evaluation/metrics.py` | `tests/test_metrics.py` | **NOT EVALUABLE** (Protokol implementasi siap; menunggu dataset uji 4 kelas berlabel di lapangan) |
| **CV-03** | Akuisisi Video RGB8 | $1280 \times 720$ piksel @ 30 FPS | `src/capture/video_capture.py` | `tests/test_e2e_latency.py` | **PASS** (Antrean bounded terikat, konversi RGB8 tervalidasi) |
| **CV-04** | Pemrosesan Real-Time | Berkelanjutan $\ge 30$ distinct frame/s | `src/pipeline.py` | `scripts/benchmark.py`, `tests/test_e2e_latency.py` | **MEASURED / BOTTLENECK DISCLOSED** (CPU: 3.74 FPS YOLO11s, 7.00 FPS YOLO11n; memerlukan GPU CUDA FP16/TensorRT untuk mencapai $\ge 30$ FPS) |
| **CV-05** | Penghitungan Kendaraan | WAPE $\le 15\%$ tanpa duplikasi | `src/counting/counter.py` | `tests/test_counting.py`, `tests/test_metrics.py` | **PASS (Algoritma & Unit Test)** / **NOT EVALUABLE (Data Lapangan)** |
| **CV-06** | Evaluasi Penghitungan | Tepat 10 periode $\times$ 5 menit dengan hitungan referensi | `src/evaluation/metrics.py` | `tests/test_metrics.py::test_wape_calculation_ten_periods` | **PASS (Protokol & Evaluator)** / Menunggu data rekaman 10 periode riil |
| **CV-07** | Estimasi Kecepatan | MAE $\le 8$ km/h berbasis homografi terkalibrasi | `src/speed/estimator.py`, `src/calibration/calibrator.py` | `tests/test_calibration.py` | **PASS (Algoritma Geometri & Unit Test)** |
| **CV-08** | Validasi Kecepatan | Minimal 30 pasangan pengukuran referensi independen | `src/evaluation/metrics.py` | `tests/test_metrics.py::test_mae_calculation_thirty_samples` | **PASS (Protokol Evaluasi)** / Menunggu 30 data speed gun lapangan |
| **CV-09** | Rentang Kecepatan | 10 – 80 km/h | `src/speed/estimator.py` | `tests/test_calibration.py`, `tests/test_metrics.py` | **PASS** (Penyaringan rentang fisik tervalidasi) |
| **CV-10** | Agregasi Terstruktur | 1 record per 60 detik (fusi LAeq_60s_dBA) | `src/aggregation/aggregator.py` | `tests/test_aggregation.py` | **PASS** (Skema JSON UTF-8 tervalidasi penuh) |

---

## 2. Pemetaan 24 Kasus Uji Otomatis

| No | Kasus Uji | Deskripsi Verifikasi | File Uji | Status |
|---|---|---|---|---|
| 1 | Label mapping 4 kelas | Memastikan 4 kelas tepat sesuai B200 | `tests/test_label_mapping.py` | **PASS** |
| 2 | Anotasi dataset tidak valid | Menolak koordinat negatif / luar rentang | `tests/test_infrastructure.py` | **PASS** |
| 3 | Kalkulasi Macro-F1 & Matriks Konfusi | Verifikasi formula F1 makro & confusion matrix | `tests/test_metrics.py` | **PASS** |
| 4 | Matching Prediksi ke Ground-Truth | One-to-one matching dengan IoU $\ge 0.50$ | `tests/test_metrics.py` | **PASS** |
| 5 | Deteksi hilang dan palsu | Pengujian kasus all-FN dan all-FP | `tests/test_metrics.py` | **PASS** |
| 6 | Class voting lintas frame | Voting bobot keyakinan untuk stabilisasi kelas | `tests/test_tracking.py` | **PASS** |
| 7 | Persistensi state pelacak | State ByteTrack bertahan lintas frame | `tests/test_tracking.py` | **PASS** |
| 8 | Pencegahan hitung ganda | Kendaraan melintasi garis hanya dihitung 1 kali | `tests/test_counting.py` | **PASS** |
| 9 | Penolakan arah berlawanan | Menolak kendaraan arah terbalik | `tests/test_counting.py` | **PASS** |
| 10 | Penanganan ID switch pelacak | Menjaga integritas lintasan saat ID berganti | `tests/test_tracking.py` | **PASS** |
| 11 | Kendaraan berhenti di garis | Tidak memicu hitungan jika belum menyeberang | `tests/test_counting.py` | **PASS** |
| 12 | Transformasi koordinat kalibrasi | Proyeksi piksel ke meter dan sebaliknya | `tests/test_calibration.py` | **PASS** |
| 13 | Konversi satuan kecepatan | Validasi formula $v = (d/\Delta t) \times 3.6$ km/h | `tests/test_calibration.py` | **PASS** |
| 14 | Penolakan lintasan kecepatan cacat | Menolak diskontinuitas dan kecepatan ekstrem | `tests/test_calibration.py` | **PASS** |
| 15 | Kalkulasi WAPE penghitungan | Evaluasi WAPE 10 periode | `tests/test_metrics.py` | **PASS** |
| 16 | Kalkulasi MAE kecepatan | Evaluasi MAE $\ge 30$ sampel referensi | `tests/test_metrics.py` | **PASS** |
| 17 | Batas interval 60 detik | Jendela setengah terbuka $[t_1, t_2)$ | `tests/test_aggregation.py` | **PASS** |
| 18 | Penjajaran timestamp ISO 8601 | Format waktu standar UTC string | `tests/test_aggregation.py` | **PASS** |
| 19 | Serialisasi JSON terstruktur | Kesesuaian skema JSON dengan fusi LAeq | `tests/test_aggregation.py` | **PASS** |
| 20 | Penanganan kalibrasi hilang | Menandai kecepatan `null` saat tidak terkalibrasi | `tests/test_calibration.py` | **PASS** |
| 21 | Penanganan dataset hilang | Menghasilkan error informatif jika path tiada | `tests/test_infrastructure.py` | **PASS** |
| 22 | Penanganan ketiadaan GPU | Fallback otomatis ke CPU tanpa kegagalan | `tests/test_infrastructure.py` | **PASS** |
| 23 | Latensi pemrosesan ujung-ke-ujung | Mengukur overhead latensi per tahap | `tests/test_e2e_latency.py` | **PASS** |
| 24 | Isolasi data mentah & track ID | Menjamin privasi telemetri tanpa gambar mentah | `tests/test_infrastructure.py` | **PASS** |
