# Computer Vision SUARA pada ESP32-S3

**Progres 1 Desember 2026.** Macro F1 terbaik pada benchmark klasifikasi publik naik dari **41,08% ke 61,95%**. Eksperimen ini memakai kotak beranotasi UVH-26 dan dijalankan di PC. Validasi target 90% untuk deteksi langsung pada ESP32-S3 masih terbuka.

## Target dan metode evaluasi

Target penerimaan adalah **Macro F1 minimal 90% untuk deteksi empat kelas** pada rekaman OV5640 yang dipisahkan menurut sesi pengambilan. Hitung F1 untuk motor, mobil, van, dan kendaraan berat, lalu ambil rata-rata tanpa pembobotan. Gunakan pencocokan satu-ke-satu per frame pada IoU minimal 0,50. Bekukan konfigurasi dan ambang berdasarkan validation sebelum membuka test. Catat FP, FN, support, dan F1 setiap kelas.

## Penyebab skor awal rendah

Pada pilot awal, data latih memiliki 358 anotasi motor dan hanya 19 anotasi van. Pada gambar uji yang diperkecil ke 160 × 120, ukuran median van sekitar 9 × 12 piksel. Sembilan van uji semuanya terlewat oleh kandidat pilot dengan sampling seimbang. Selain itu, jalur uji RF memakai masker kotak penuh sehingga beberapa fitur bentuk tidak punya variasi yang akan tersedia pada masker foreground di pipeline sebenarnya.

## Data dan eksperimen

UVH-26 berisi frame CCTV beranotasi. Bagian awal memiliki 72 frame train, 24 validation, dan 32 test. Eksperimen perluasan mengambil 384 frame train tambahan dari rilis yang sama dan mengutamakan frame yang berisi van dan kendaraan berat. Hasilnya 456 frame train dengan 2.695 motor, 1.542 mobil, 241 van, dan 474 kendaraan berat. Semua label empat kelas pada tiap frame ikut dilatih. Hash SHA-256 gambar dan label memastikan validation dan test identik dengan pilot. Kotak yang kecil tetap dihitung pada test. ID kamera tidak tersedia pada anotasi publik yang dipakai, sehingga pemisahan kamera belum dapat diaudit untuk eksperimen publik ini. [UVH-26](https://huggingface.co/datasets/iisc-aim/UVH-26)

- **RF firmware Q8.** Pertahankan 12 pohon, kedalaman 7, dan 20 fitur grayscale. Bandingkan tanpa sampling ulang dengan peluang sampling per kotak yang proporsional terhadap `1 / sqrt(frekuensi kelas)` dan `1 / frekuensi kelas`. Pilih konfigurasi dari Macro F1 validation pada pohon hasil ekspor Q8. [Chen, Liaw, dan Breiman](https://statgrades.berkeley.edu/~breiman/RandomForests/cc_papers.htm)
- **CNN kecil untuk kotak objek.** Ambil kotak dari frame grayscale 160 × 120 atau 320 × 240. Ubah ukuran patch dengan mempertahankan aspek, lalu beri padding menjadi 32 × 32. Gunakan tiga lapisan konvolusi, pooling, dan keluaran empat kelas. Sampling train memakai akar kebalikan frekuensi kelas dan augmentasi flip horizontal serta perubahan pencahayaan. Pilih resolusi dan epoch melalui validation. Ini eksperimen host untuk menguji apakah detail spasial yang lebih kaya membantu.

## Hasil pada 331 kotak uji yang sama

| Model | Macro F1 | Motor | Mobil | Van | Kendaraan berat |
| --- | ---: | ---: | ---: | ---: | ---: |
| RF firmware yang dilatih sintetis | 26,95% | 72,68% | 7,92% | 7,21% | 20,00% |
| RF Q8 pilot dengan sampling seimbang | 41,08% | 84,75% | 55,56% | 0,00% | 24,00% |
| RF Q8 dengan tambahan 384 frame train | 47,28% | 89,11% | 68,90% | 0,00% | 31,11% |
| CNN kecil dengan tambahan 384 frame train, sumber 320 × 240 | **61,95%** | 90,27% | 73,96% | 31,58% | 52,00% |

RF yang dipilih memakai akar kebalikan frekuensi kelas. Macro F1 validation 51,97% dan header hasil ekspor berukuran 33.504 B. Untuk CNN, Macro F1 validation 58,67% dari sumber 320 × 240 dibanding 51,89% dari 160 × 120. CNN yang dipilih mengenali tiga dari sembilan van uji. Empat van menjadi mobil dan dua menjadi motor. Sembilan van terlalu sedikit untuk mengukur ketahanan antar kondisi pencahayaan dan sudut pandang.

Semua skor di atas memakai kotak ground truth, sehingga eksperimen ini belum mengukur recall dari background subtraction, false alarm deteksi, penggabungan kendaraan, atau konsistensi tracker. RF dievaluasi dari ekspor Q8 di host. CNN diuji dalam FP32 di PC. Percobaan kuantisasi host berhenti karena build PyTorch Windows tidak mendukung engine x86 quantized yang dipilih. Akurasi INT8, latency, dan memori di ESP32-S3 belum diukur. Saat pemeriksaan tidak ada port serial yang terdeteksi.

## Arah riset implementasi di ESP32-S3

1. **Ukur bottleneck deteksi.** Putar ulang rekaman berurutan kamera OV5640. Laporkan recall proposal foreground pada IoU 0,50 dan Macro F1 dari keluaran akhir. Jika van belum memperoleh kotak sejak awal, periksa framing, ROI, batas luas blob, pencahayaan, dan penggabungan objek sebelum mengganti classifier.
2. **Uji CNN kecil pada crop QVGA.** Firmware saat ini mengambil grayscale 320 × 240, menurunkannya ke 160 × 120, lalu mengembalikan framebuffer ke driver. Untuk mencoba CNN pada detail QVGA, buat proposal pada 160 × 120, petakan koordinatnya ke QVGA, siapkan patch 32 × 32 selagi framebuffer valid, lalu kembalikan buffer sebelum inferensi. Satu frame QVGA grayscale berisi 76.800 B dan satu patch grayscale 1.024 B, di luar buffer model dan aktivasi. Batasi jumlah patch per frame dan ukur jeda akuisisi aktual. [Driver kamera SUARA](ESP32/components/camera_driver/src/camera_driver.cpp) · [Dokumentasi esp32-camera](https://github.com/espressif/esp32-camera)
3. **Bandingkan Q8 RF dan CNN INT8.** Untuk CNN, kalibrasikan kuantisasi hanya dengan train. Ukur kesetaraan prediksi host dan ESP32, Macro F1 per kelas, penggunaan Flash, RAM/PSRAM, dan latency p95. Jika proposal foreground menjadi sumber kasus terlewat terbesar, evaluasi juga detektor kecil kuantisasi INT8 yang bekerja langsung pada frame. Ukur FPS dengan audio dan Wi-Fi aktif serta periksa gap audio. [Panduan kuantisasi ESP-DL](https://docs.espressif.com/projects/esp-dl/en/latest/tutorials/how_to_quantize_model.html)
4. **Bekukan test lapangan.** Tambah sampel van dari beberapa sesi OV5640 dan catat definisi van untuk angkot, minibus, dan MPV sebelum anotasi. Sisihkan sesi atau sudut kamera utuh. Laporkan jumlah sampel dan F1 tiap kelas, selain nilai rata-rata. Gunakan **90% Macro F1 end-to-end** sebagai batas penerimaan.

## Cara menjalankan ulang

Jalankan dari root repo dengan Python 3.11, NumPy, dan OpenCV. Eksperimen CNN juga memerlukan PyTorch. Simpan data dan hasil di direktori kerja yang memiliki ruang beberapa GB. Gunakan direktori pilot yang kosong pada import pertama.

```powershell
$run = Join-Path $env:TEMP 'suara-uvh26'
$tools = 'ESP32/tools/training'
python "$tools/prepare_uvh26.py" --cache "$run/cache" --output "$run/pilot"
python "$tools/expand_uvh26.py" "$run/pilot" "$run/cache/UVH-26-ST-Train.json" "$run/expanded"
python "$tools/benchmark_uvh_rf.py" "$tools" "$run/expanded" "$run/rf"
python "$tools/benchmark_uvh_patches.py" "$tools" "$run/expanded" "$run/cnn"
```
