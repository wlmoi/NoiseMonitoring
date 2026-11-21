# Penjelasan Algoritma — Sistem Monitoring Lalu Lintas B200

Dokumen rekayasa ini ditujukan kepada penyelia teknis (*engineering supervisors*) untuk menjelaskan secara transparan prinsip kerja ilmiah dari setiap tahapan pipeline computer vision B200.

---

## 1. Alur Pemrosesan 6 Tahap

Sistem memproses aliran video frame-demi-frame melalui urutan terstruktur berikut:

$$\text{Frame} \longrightarrow \text{YOLO11s} \longrightarrow \text{ByteTrack} \longrightarrow \text{Counting} \longrightarrow \text{Speed} \longrightarrow \text{Agregasi 60s}$$

---

## 2. Rincian Setiap Tahap Algoritma

### Tahap 1 — Akuisisi Video
- **Format:** Resolusi $1280 \times 720$ piksel, 3 saluran warna (RGB8), target 30 FPS.
- **Timestamping:** Setiap frame diberi cap waktu tangkapan presisi (`capture_timestamp`) menggunakan jam monotonik sistem (`time.monotonic()`) pada saat frame tiba di penyangga kamera, bukan saat selesai diproses.
- **Kebijakan Antrean:** Antrean berkapasitas terbatas (kapasitas 8 frame). Frame terlama dibuang jika antrean penuh guna mempertahankan latensi ujung-ke-ujung yang rendah.

### Tahap 2 — Deteksi Kendaraan YOLO11s (4 Kelas B200)
- Menggunakan arsitektur Ultralytics YOLO11s Object Detection (rilis September 2024).
- Model menghasilkan koordinat kotak pembatas ($x_1, y_1, x_2, y_2$), probabilitas kelas, dan skor keyakinan (*confidence*).
- Diterapkan ambang batas keyakinan ($\text{conf} \ge 0.35$) dan Non-Maximum Suppression ($\text{IoU} \ge 0.45$).
- **4 Kelas Kendaraan B200:**
  - `0: motorcycle` (Sepeda motor dan kendaraan roda dua bermotor)
  - `1: car` (Mobil penumpang pribadi)
  - `2: van` (Kendaraan komersial ringan tertutup / minibus)
  - `3: heavy_vehicle` (Bus, truk, kendaraan berat lainnya)

### Tahap 3 — Pelacakan Multi-Objek ByteTrack & Stabilisasi Kelas
- ByteTrack mempertahankan asosiasi objek yang konsisten pada frame-frame berurutan, memanfaatkan deteksi berkeyakinan tinggi dan rendah untuk menangani oklusi parsial.
- **Titik Jangkar Tanah (Ground Anchor):** Dihitung sebagai titik tengah alas kotak pembatas kendaraan:
  $$\text{anchor} = \left(\frac{x_1 + x_2}{2}, y_2\right)$$
- **Stabilisasi Kelas (Confidence-Weighted Voting):**
  Deteksi per frame dapat mengalami fluktuasi sementara akibat perubahan sudut atau pencahayaan (misalnya *car* $\rightarrow$ *van* $\rightarrow$ *car*).
  Sistem mengumpulkan riwayat pasangan $(\text{class\_id}_i, \text{conf}_i)$ hingga $N$ observasi terakhir. Kelas akhir kendaraan ditentukan oleh akumulasi skor keyakinan tertinggi:
  $$c^* = \arg\max_{c} \sum_{i \in \text{history}, c_i = c} \text{conf}_i$$

### Tahap 4 — Penghitungan Kendaraan Garis Virtual Berarah
- Penghitungan didasarkan pada perpotongan garis virtual (*virtual line crossing*), bukan sekadar menjumlahkan deteksi frame.
- Menguji apakah segmen perpindahan jangkar tanah $P_{\text{prev}} \rightarrow P_{\text{curr}}$ memotong segmen garis hitung $A \rightarrow B$.
- **Pemeriksaan Arah Perjalanan:**
  Menggunakan arah perkalian silang 2D atau vektor pergeseran vertikal/horizontal sesuai konfigurasi (`top_to_bottom`, `bottom_to_top`, atau `both`).
- **Pencegahan Hitung Ganda:**
  Setiap penyeberangan yang valid dicatat ke dalam pasangan kunci unik $( \text{track\_id}, \text{line\_id} )$. Selama kendaraan dengan `track_id` tersebut masih berada dalam sesi pelacakan, kendaraan tidak akan dihitung kembali meskipun berhenti di atas garis atau bergerak bolak-balik.

### Tahap 5 — Kalibrasi Kamera (Homografi Ground-Plane)
- Kamera perspektif memiliki distorsi jarak: 1 piksel di kejauhan merepresentasikan jarak fisik yang jauh lebih panjang daripada 1 piksel di dekat kamera.
- Digunakan transformasi homografi bidang datar $3 \times 3$ ($H$):
  $$\begin{bmatrix} X \\ Y \\ 1 \end{bmatrix}_{\text{dunia}} \sim H \begin{bmatrix} x \\ y \\ 1 \end{bmatrix}_{\text{piksel}}$$
- Dihitung dari minimal 4 pasangan titik referensi terukur di jalan menggunakan algoritma RANSAC.
- **Pemberitahuan Rekayasa:** Jika kalibrasi belum dilakukan, sistem secara eksplisit menetapkan status kalibrasi sebagai `TIDAK ADA` dan menandai estimasi kecepatan sebagai `null` (tidak valid). Sistem tidak pernah membuat angka kecepatan fiktif.

### Tahap 6 — Estimasi Kecepatan Kendaraan
- Koordinat jangkar tanah kendaraan diproyeksikan ke bidang dunia nyata $(X, Y)$ dalam meter.
- Diterapkan pemulusan lintasan (moving-average smoothing) untuk meredam jitter piksel.
- Perpindahan total dihitung sepanjang segmen lintasan:
  $$d = \sum_{j=1}^{m-1} \sqrt{(X_{j+1} - X_j)^2 + (Y_{j+1} - Y_j)^2}$$
- Kecepatan fisik dihitung terhadap waktu tempuh aktual $\Delta t = t_{\text{akhir}} - t_{\text{awal}}$:
  $$v = \frac{d}{\Delta t} \times 3.6 \quad [\text{km/h}]$$
- **Kriteria Penolakan (Rejection):**
  Estimasi ditolak (dinyatakan tidak valid) apabila:
  1. Kalibrasi geometri tidak tersedia.
  2. Durasi pengamatan terlalu singkat ($\Delta t < 0.4$ s) atau jarak tempuh $< 2.0$ meter.
  3. Terjadi diskontinuitas posisi abnormal (lonjakan pelacakan / ID switch).
  4. Kecepatan di luar rentang fisik masuk akal ($v < 1$ km/h atau $v > 150$ km/h).
  5. Objek berada di luar batas poligon kalibrasi jalan.

### Tahap 7 — Agregasi 60 Detik & JSON Payload
- Setiap detik ke-60, sistem menghasilkan satu rekaman data terstruktur pada jendela interval setengah terbuka:
  $$[\text{interval\_start}, \text{interval\_end})$$
- Kecepatan rata-rata dihitung hanya dari estimasi kendaraan unik yang berstatus valid. Jika tidak ada sampel valid, kolom bernilai `null` (bukan 0.0).
- Skema JSON memuat slot `laeq_60s_dba` untuk integrasi langsung dengan sensor pengukuran kebisingan lingkungan pada proyek B200.
