# Asal-Usul Dataset & Panduan Anotasi 4 Kelas B200

## 1. Keterbatasan Model Pretrained dan Kebutuhan Dataset Khusus

Bobot standar Ultralytics YOLO11 (`yolo11s.pt`) dilatih pada dataset publik COCO (80 kelas). COCO mendefinisikan kelas kendaraan seperti `car`, `motorcycle`, `bus`, dan `truck`, tetapi **tidak membedakan kelas van dari mobil penumpang biasa** serta menggabungkan kategori kendaraan komersial ringan.

Oleh karena itu, untuk memenuhi spesifikasi ketat B200 yang mewajibkan tepat 4 kelas kendaraan:
1. `0: motorcycle`
2. `1: car`
3. `2: van`
4. `3: heavy_vehicle`

Diperlukan alur anotasi dan fine-tuning model khusus.

---

## 2. Kebijakan Anotasi Baku (Annotation Policy)

Semua penganotasi data (*annotators*) wajib mematuhi aturan baku berikut untuk mencegah ambiguitas dan ketidakkonsistenan label:

| Kasus Kendaraan | Aturan Klasifikasi B200 |
|---|---|
| **Mobil Penumpang vs. Van** | **Car (1):** Kendaraan sedan, hatchback, SUV, MPV keluarga pribadi dengan jendela penuh.<br>**Van (2):** Kendaraan komersial ringan tertutup berbentuk kotak (box van, blind van, panel van) atau minibus komersial angkutan umum. |
| **Van vs. Truk** | **Van (2):** Kendaraan berbobot $< 3.5$ ton dengan bodi tertutup terintegrasi.<br>**Heavy Vehicle (3):** Truk dengan bak kargo terbuka, truk kontainer, truk tangki, dump truck, atau kendaraan berbobot $\ge 3.5$ ton. |
| **Bus vs. Heavy Vehicle** | Semua jenis bus (bus kota, bus antar-kota, bus pariwisata, mikrobus $> 8$ kursi penumpang) dikelompokkan ke dalam **Heavy Vehicle (3)**. |
| **Oklusi Parsial (*Partial Occlusion*)** | Labeli jika minimal 30% dari bodi kendaraan terlihat dan dapat diidentifikasi kelasnya. Buat kotak pembatas mengelilingi seluruh estimasi bodi kendaraan. |
| **Kendaraan Jarak Jauh (*Small Vehicles*)** | Kendaraan yang memiliki dimensi lebih kecil dari $20 \times 20$ piksel diabaikan (*skip*) karena fitur visual tidak memadai untuk klasifikasi 4 kelas yang reliabel. |
| **Lalu Lintas Padat (*Dense Traffic*)** | Setiap kendaraan yang dapat dibedakan harus diberi kotak pembatas individual. Jangan menggabungkan beberapa kendaraan dalam satu kotak. |
| **Visibilitas Rendah / Malam Hari** | Gunakan bentuk siluet lampu depan/belakang dan kontur bodi untuk menentukan kelas. Jika benar-benar ambigu, lewati frame tersebut. |

---

## 3. Rekomendasi Sumber Dataset Publik dan Lisensi

| Dataset | Lisensi | Relevansi B200 | Penyesuaian yang Diperlukan |
|---|---|---|---|
| **BDD100K** | BSD 3-Clause | Sangat Tinggi | Memiliki label `car`, `bus`, `truck`, `motorcycle`. Sampel van perlu dipisahkan dari kategori car. |
| **UA-DETRAC** | Non-commercial Academic | Tinggi | Rekaman lalu lintas jalan raya nyata dengan kondisi cuaca bervariasi. Perlu remapping ke 4 kelas B200. |
| **COCO Traffic Subset** | CC BY 4.0 | Menengah | Berguna untuk inisialisasi bobot dasar motor dan mobil. |
| **VisDrone** | Academic Research Only | Rendah-Menengah | Sudut pandang drone (top-down), kurang merepresentasikan kamera pinggir jalan B200. |

---

## 4. Protokol Pemisahan Dataset (*Data Split Strategy*)

Untuk mencegah kebocoran data (*data leakage*):
- **Dilarang keras** membagi frame video secara acak murni (*random frame split*) dari satu rekaman kontinu yang sama ke dalam split `train` dan `test`. Hal ini akan menyebabkan frame yang hampir identik berada di kedua split sehingga metrik akurasi menjadi over-optimistik dan palsu.
- **Wajib menggunakan Session/Location Grouping:** Split data harus dikelompokkan berdasarkan sesi waktu perekaman, lokasi jalan, atau kamera yang berbeda:
  - `dataset/images/train/` (70% total sesi perekaman)
  - `dataset/images/val/` (15% total sesi perekaman)
  - `dataset/images/test/` (15% total sesi perekaman independen)
