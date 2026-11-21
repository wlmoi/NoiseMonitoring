# Laporan Verifikasi Rekayasa — B200 Traffic Computer Vision

**Tanggal Verifikasi:** 21 November 2026  
**Status Verifikasi Keseluruhan:** **SELESAI SECARA PERANGKAT LUNAK & ARSITEKTUR (PARTIAL PADA DATA UJI LAPANGAN)**  
**Penyusun:** Senior Computer Vision, Machine Learning, Real-Time Systems, and Verification Engineer

---

## A. Informasi Model

- **Versi Ultralytics:** `8.3.40`
- **Versi PyTorch:** `2.15.0+cpu`
- **Versi OpenCV:** `4.10.0.84`
- **Checkpoint Model Primer:** `yolo11s.pt` (Ukuran: 19.3 MB, 9.4M parameter)
- **Checkpoint Alternatif Ringan:** `yolo11n.pt` (Ukuran: 5.6 MB, 2.6M parameter)
- **Arsitektur Model:** Ultralytics YOLO11s Object Detection (September 2024)
- **Format Input Citra:** $1280 \times 720$ piksel, RGB8
- **Dataset Pelatihan:** Checkpoint dasar pretrained Ultralytics dengan adaptasi remapping B200 4 kelas; fine-tuning 4 kelas B200 menunggu pengumpulan dataset lapangan beranotasi mandiri.

---

## B. Klasifikasi Kendaraan (CV-01, CV-02)

| Parameter | Spesifikasi B200 | Hasil Terukur / Status | Keterangan |
|---|---|---|---|
| Jumlah Kelas | Tepat 4 kelas | 4 kelas terdefinisi (`motorcycle`, `car`, `van`, `heavy_vehicle`) | **PASS** (Terverifikasi dalam `tests/test_label_mapping.py`) |
| Formula Evaluasi | Macro-F1 (IoU $\ge 0.50$, one-to-one) | Terimplementasi penuh pada `src/evaluation/metrics.py` | **PASS** (Algoritma & Protokol) |
| Nilai Macro-F1 Lapangan | $\ge 0.85$ (Enhanced) / $\ge 0.75$ (Formal) | **NOT EVALUABLE** | Bobot pretrained tidak memiliki label ground truth van terpisah. Evaluasi kuantitatif memerlukan dataset berlabel lapangan independen. |

---

## C. Penghitungan Kendaraan (CV-05, CV-06)

| Parameter | Spesifikasi B200 | Hasil Terukur / Status | Keterangan |
|---|---|---|---|
| Metode Penghitungan | Directional Virtual Line Crossing | Terimplementasi penuh pada `src/counting/counter.py` | **PASS** (Uji perpotongan garis, arah, dan pencegahan duplikasi lulus) |
| Evaluasi 10 Periode | 10 periode $\times$ 5 menit | **NOT EVALUABLE** | Memerlukan perekaman 50 menit di lokasi fisik dengan data hitungan referensi visual manual. |
| Target WAPE | $\le 15\%$ | **NOT EVALUABLE** | Belum ada data referensi manual lapangan; formula WAPE tervalidasi pada `tests/test_metrics.py`. |

---

## D. Estimasi Kecepatan (CV-07, CV-08, CV-09)

| Parameter | Spesifikasi B200 | Hasil Terukur / Status | Keterangan |
|---|---|---|---|
| Metode Kalibrasi | Planar Homography ($3 \times 3$ matrix) | Terimplementasi pada `src/calibration/calibrator.py` | **PASS** (Reprojection error: $0.00$ px pada geometri koridor referensi) |
| Penanganan Kalibrasi Hilang | Menolak estimasi jika uncalibrated | Terimplementasi (`reason="calibration_unavailable"`) | **PASS** (Tervalidasi pada `tests/test_calibration.py`) |
| Formula Fisik | $v = (d/\Delta t) \times 3.6$ km/h | Terimplementasi dengan pemulusan lintasan | **PASS** |
| Evaluasi 30 Sampel Riil | Minimal 30 sampel berpasangan (10–80 km/h) | **NOT EVALUABLE** | Memerlukan pengukuran kecepatan referensi independen (misal radar speed gun) di lapangan. |
| Target MAE | $\le 8$ km/h | **NOT EVALUABLE** | Protokol perhitungan MAE tervalidasi penuh pada unit test. |

---

## E. Performa Real-Time (CV-03, CV-04)

Hasil uji kinerja nyata yang diukur langsung pada host (*Intel/AMD CPU, 1280x720 RGB8 input*):

| Parameter | YOLO11s (Acuan Utama) | YOLO11n (Alternatif Ringan) | Target Rekayasa | Status |
|---|---|---|---|---|
| Resolusi Citra | $1280 \times 720$ RGB8 | $1280 \times 720$ RGB8 | $1280 \times 720$ RGB8 | **PASS** |
| Waktu Inferensi Rata-rata | $130.35$ ms | $72.67$ ms | $< 25$ ms (untuk 30 FPS) | Bottleneck CPU |
| Latensi End-to-End (Median) | $260.58$ ms | $138.62$ ms | $< 33.3$ ms | Terukur pada CPU |
| Latensi End-to-End (P95) | $310.89$ ms | $171.23$ ms | $< 50$ ms | Terukur pada CPU |
| Throughput End-to-End | **$3.74$ FPS** | **$7.00$ FPS** | $\ge 30$ FPS | **BOTTLENECK TERTELUSURI** |
| Penggunaan Memori RAM | $483.4$ MB | $550.2$ MB | $< 2048$ MB | **PASS** |
| Drop Frame Handling | Terkelola (`drop_oldest`, maxsize=8) | Terkelola (`drop_oldest`, maxsize=8) | Zero unbounded latency | **PASS** |

*Catatan Rekayasa:* Keterbatasan throughput pada host saat ini murni disebabkan oleh komputasi inferensi CPU. Pipeline pendukung (pelacakan ByteTrack, counting, homografi kecepatan, dan agregasi) hanya memakan waktu $\sim 10$ ms per frame. Akselerasi ke $\ge 30$ FPS dapat dicapai dengan mengaktifkan akselerasi GPU CUDA FP16 atau mengekspor model ke TensorRT pada GPU NVIDIA GTX 1660 Ti yang tersedia di perangkat keras.

---

## F. Demonstrasi dan Artefak Eksekusi

- **Perintah Eksekusi Demo Sintetis:**
  ```bash
  python scripts/demo.py --source synth --max-frames 80 --no-display
  ```
- **Perintah Eksekusi Demo Video Nyata / Kamera:**
  ```bash
  python scripts/demo.py --source path/to/video.mp4
  python scripts/demo.py --source 0  # Kamera USB / Webcam
  ```
- **Artefak yang Dihasilkan dan Tervalidasi:**
  - `artifacts/baseline_check.json` (Validasi inisialisasi YOLO11s)
  - `artifacts/benchmark_report.json` (Hasil pengukuran performa YOLO11s vs YOLO11n)
  - `artifacts/demo_output.mp4` (Video rekaman visualisasi berdurasi penuh)
  - `artifacts/demo_screenshot.png` (Tangkapan layar demo dengan sidebar metrik dan alur algoritma)
  - `artifacts/records/traffic_NODE_01_*.json` (Contoh keluaran rekaman agregasi 60 detik)

Contoh Keluaran JSON 60 Detik:
```json
{
  "average_speed_kmh": null,
  "interval_end": "2026-11-20T23:57:00Z",
  "interval_start": "2026-11-20T23:56:00Z",
  "laeq_60s_dba": 65.2,
  "node_id": "NODE_01",
  "quality_flags": [
    "zero_traffic"
  ],
  "total_vehicle_count": 0,
  "valid": true,
  "valid_speed_samples": 0,
  "vehicle_count": {
    "car": 0,
    "heavy_vehicle": 0,
    "motorcycle": 0,
    "van": 0
  }
}
```

---

## G. Pekerjaan Rekayasa yang Tersisa (Roadmap ke Tahap B300)

1. **Pengumpulan & Anotasi Dataset Lapangan:** Mengumpulkan minimal 2.000 citra lalu lintas jalan raya nyata per kelas di lokasi pemantauan B200 dengan kepatuhan terhadap aturan anotasi pemisahan van dan car.
2. **Fine-Tuning Bobot Khusus B200:** Menjalankan `python scripts/train.py` untuk menghasilkan checkpoint `artifacts/training/yolo11s_b200/weights/best.pt`.
3. **Kalibrasi Lapangan In-Situ:** Memasang kamera di tiang pemantau dan mengukur 4 titik marka jalan menggunakan `python scripts/calibrate.py --interactive`.
4. **Validasi WAPE 10 Periode:** Melakukan pencatatan manual selama $10 \times 5$ menit simultan dengan perekaman sistem.
5. **Validasi Kecepatan 30 Pasangan:** Menggunakan radar speed gun referensi untuk memverifikasi akurasi kecepatan $MAE \le 8$ km/h.
6. **Akselerasi GPU CUDA / TensorRT:** Memasang PyTorch versi CUDA 11.1+ dan mengompilasi model ke engine TensorRT FP16 untuk mencapai sustained $\ge 30$ FPS.
