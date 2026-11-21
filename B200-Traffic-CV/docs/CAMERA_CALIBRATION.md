# Panduan Kalibrasi Kamera — Geometri Jalan B200

## 1. Mengapa Kalibrasi Diperlukan?

Kamera pemantau lalu lintas terpasang pada ketinggian tertentu dengan sudut kemiringan perspektif (*tilt & pitch*). Akibat distorsi perspektif tersebut:
- Dua kendaraan yang bergerak dengan kecepatan fisik nyata yang sama (misal $60$ km/h) akan menempuh jumlah piksel per detik yang sangat berbeda tergantung posisinya (di dekat kamera vs. di kejauhan).
- Rasio piksel-ke-meter konstan ($1 \text{ px} = k \text{ m}$) tidak berlaku pada kamera perspektif.
- Menggunakan rasio konstan tanpa kalibrasi akan menghasilkan kesalahan estimasi kecepatan yang sangat besar.

Oleh karena itu, sistem B200 menerapkan **Transformasi Homografi Bidang Datar (*Planar Homography*)**.

---

## 2. Model Matematika Homografi

Untuk permukaan jalan yang mendekati bidang datar, hubungan antara koordinat piksel citra $(u, v)$ dan koordinat dunia nyata $(X, Y)$ dalam satuan meter dimodelkan oleh matriks homografi $3 \times 3$ berbobot 8 derajat kebebasan:

$$\begin{bmatrix} X' \\ Y' \\ w \end{bmatrix} = \begin{bmatrix} h_{11} & h_{12} & h_{13} \\ h_{21} & h_{22} & h_{23} \\ h_{31} & h_{32} & h_{33} \end{bmatrix} \begin{bmatrix} u \\ v \\ 1 \end{bmatrix}$$

Dengan koordinat kartesian dunia:
$$X = \frac{X'}{w}, \quad Y = \frac{Y'}{w}$$

Dibutuhkan minimal **4 pasang titik non-kolinear** yang diketahui koordinat pikselnya dan koordinat fisik meternya di lapangan.

---

## 3. Prosedur Kalibrasi Lapangan Langkah-demi-Langkah

1. **Pemasangan Penanda di Jalan:**
   Pasang minimal 4 titik kerucut (*cones*) atau gunakan marka jalan yang terukur jelas (misalnya garis zebra cross atau batas lajur).
   Ukur jarak fisik antar-penanda menggunakan meteran laser atau pita ukur (misal persegi panjang $7.0 \text{ m} \times 20.0 \text{ m}$).

2. **Eksekusi Script Kalibrasi:**
   Jalankan script kalibrasi terintegrasi:
   ```bash
   python scripts/calibrate.py --video video_lapangan.mp4 --interactive
   ```
   Atau masukkan koordinat titik secara terprogram pada `configs/calibration.yaml`.

3. **Verifikasi Kesalahan Reproyeksi (*Reprojection Error*):**
   Sistem secara otomatis menghitung kesalahan rata-rata reproyeksi piksel:
   $$\text{Error}_{\text{reproj}} = \frac{1}{N} \sum_{i=1}^N \| \mathbf{p}_i - H^{-1} \mathbf{P}_i \|_2$$
   **Kriteria Keberterimaan:** $\text{Error}_{\text{reproj}} \le 5.0$ piksel.

4. **Status Kalibrasi dalam Pipeline:**
   Jika file kalibrasi belum terisi atau berstatus `uncalibrated`, sistem secara otomatis menandai status kecepatan sebagai `null` dan menambahkan flag `"calibration_unavailable"`. Sistem **tidak pernah merekayasa angka km/h** saat kalibrasi belum tersedia.
