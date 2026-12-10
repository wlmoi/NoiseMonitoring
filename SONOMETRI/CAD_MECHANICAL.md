# SONOMETRI — Rancangan Mekanik, CAD 1:1 mm & Strategi Casing IP54

Dokumen ini merancang integrasi mekanik SONOMETRI dengan mengutamakan **opsi awal: Box komersial bergasket + dudukan (internal tray) cetak 3D**, dibandingkan secara objektif terhadap opsi **casing kustom cetak 3D penuh**. Seluruh berkas STL 1:1 mm (skala milimeter) dihasilkan secara deterministik oleh [`generate_sonometri_cad.py`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/cad/generate_sonometri_cad.py).

> [!CAUTION]
> **Batas Klaim IP54 (`IEC 60529`)**:
> - **IP54 adalah TARGET rakitan lengkap** (box + gasket tutup + jendela kamera + vent akustik mikrofon + cable gland + kepala mikrofon eksternal).
> - Label IP65 pada box kosong atau cable gland dari toko **TIDAK membuktikan** perangkat SONOMETRI yang sudah dilubangi memenuhi IP54.
> - **DILARANG** melakukan uji cipratan air improvisasi pada elektronik hidup! Uji kebocoran casing awal wajib dilakukan dengan **kertas tisu/indikator kering tanpa modul elektronik di dalamnya**.

---

## 1. Perbandingan Opsi Casing: Box Bergasket + Tray Cetak (Direkomendasikan) vs Casing Kustom Cetak

| Kriteria Rekayasa | Opsi A: Box ABS/PC Bergasket + Internal Tray 3D *(UTAMA)* | Opsi B: Casing Kustom 3D-Print Penuh *(PEMBANDING)* |
|---|---|---|
| **Kualitas Seal Tutup** | Gasket EPDM/silikon pabrikan, alur presisi, dinding injeksi kedap air (tanpa porositas antar-lapisan FDM) | Rawan rembesan mikro antar-lapisan FDM kecuali dicetak resin/SLS atau dilapisi epoxy |
| **Kecepatan Iterasi** | Cepat: cukup cetak ulang tray internal (`~2 jam`) bila revisi PCB/baterai berubah | Lambat: cetak ulang seluruh body + tutup (`~6–10 jam`) |
| **Biaya & Risiko Gagal** | Rendah, siap lapangan segera | Sedang; toleransi alur O-ring sensitif terhadap penyusutan filamen |
| **Kontrol Bukaan Kustom** | Perlu pengeboran presisi untuk jendela kamera, port `MIC-0M`, dan cable gland (diberi seal & collar cetak 3D) | Semua bukaan bisa didesain parametrik langsung di CAD |
| **Ruang Antena Wi-Fi** | Box ABS/PC non-logam transparan terhadap RF 2.4 GHz (pastikan sisi antena ESP32-S3 menghadap dinding bebas logam/baterai) | Sama-sama plastik non-logam (PETG/ASA) |
| **Keputusan Awal** | **DIPILIH SEBAGAI BASELINE MEKANIK SONOMETRI** | Disimpan sebagai opsi iterasi pasca-konfirmasi seluruh dimensi PCB fisik |

---

## 2. Daftar Pengukuran Fisik Wajib Sebelum Penetapan Dimensi Final (`PROVISIONAL`)

Karena revisi PCB fisik + baseboard + ukuran box Shopee aktual belum diukur dengan jangka sorong, dimensi di bawah bersifat **PROVISIONAL** (mudah diubah pada parameter atas `generate_sonometri_cad.py`):

| Dimensi Kritis | Nilai Provisional Saat Ini | Wajib Diukur Sebelum Cetak Final |
|---|---|---|
| Dimensi dalam bersih box bergasket | `146 × 80 × 52 mm` (untuk box luar ~`158 × 90 × 60 mm`) | Ukur panjang/lebar/tinggi bersih dinding dalam & posisi boss baut bawaan box |
| Dimensi modul ESP32-S3 CAM (ESP-0100) | `58.0 × 28.0 mm` (tinggi + header `~14 mm`) | Ukur PCB aktual + posisi tepat lensa OV5640 & slot microSD |
| Akses microSD & USB-C | Clearance ≥ `18 mm` di sisi microSD/USB | Pastikan kartu microSD bisa ditarik/pasang tanpa melepas tray |
| Ruang baterai / powerbank internal | `95 × 46 × 22 mm` (kompartemen terpisah dengan tali velcro) | Ukur powerbank/LiFePO4 aktual + sudut tekuk kabel USB (`R ≥ 15 mm`) |
| Posisi antena PCB ESP32-S3 | Keep-out zone ≥ `12 mm` dari baterai & kawat logam | Arahkan ujung antena ke dinding atas/samping bebas penghalang |
| Diameter lubang cable gland | `PG7` (`Ø12.5 mm` lubang panel) untuk daya; `PG9` (`Ø15.2 mm`) untuk kabel STP `MIC-1M/10M` | Verifikasi ukuran ulir gland aktual |

---

## 3. Daftar Bagian CAD yang Dihasilkan (`SONOMETRI/cad/`)

Semua STL dihasilkan pada skala **1:1 milimeter** (orientasi siap cetak tanpa support berat, direkomendasikan filamen **PETG** atau **ASA** dengan dinding ≥ `2.0 mm`, infill `25%`):

1. **[`sonometri_internal_tray.stl`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/cad/sonometri_internal_tray.stl)** (`142 × 76 × 14 mm`):
   - Dudukan internal untuk box bergasket dengan **kompartemen terpisah**:
     - Zona PCB `ESP32-S3 CAM` (4 boss standoff M3 + rel tepi anti-geser + ruang akses slot microSD & USB-C),
     - Zona `OLED 1.3"` miring/datar di sisi atas,
     - Zona kompartemen catu/powerbank dengan dinding pembatas & slot strap pengikat,
     - Kanal perutean kabel (`cable channel`) agar kabel daya terpisah dari jalur I²S mikrofon dan zona antena Wi-Fi.
2. **[`sonometri_mic0m_vent_cap.stl`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/cad/sonometri_mic0m_vent_cap.stl)** (`Ø24 mm × 10 mm`):
   - Tutup/housing port mikrofon eksternal untuk konfigurasi **`MIC-0M`** yang dipasang pada dinding box: dilengkapi saluran akustik pusat `Ø4.0 mm` (bebas resonansi Helmholtz pada pita ukur utama), dudukan rata untuk membran hidrofobik ePTFE, dan alur seal O-ring ke dinding box.
3. **[`sonometri_strain_relief_collar.stl`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/cad/sonometri_strain_relief_collar.stl)** (`32 × 22 × 16 mm`):
   - Klem strain-relief mekanik & adapter dudukan untuk kabel STP **`MIC-1M` / `MIC-10M`** di sisi dalam gland agar tarikan kabel lapangan tidak membebani solderan PCB transceiver diferensial.
4. **[`sonometri_mic_head_housing.stl`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/cad/sonometri_mic_head_housing.stl)** (`46 × 26 × 20 mm`):
   - Casing kepala mikrofon eksternal tunggal (dipakai bersama oleh **`MIC-1M`** dan **`MIC-10M`**) yang menampung breakout `INMP441`, board kecil transceiver LVDS + LDO `3.3 V`, bukaan vent akustik di depan, dan dudukan gland di belakang.

---

## 4. BOM Mekanik & Pengujian Akustik Casing

### 4.1 BOM Mekanik Ringkas
- 1× Box ABS/PC bergasket EPDM (kandidat Shopee #5).
- 1–2× Cable gland nilon bergasket (`PG7` daya, `PG9` kabel STP mic).
- 4× Standoff nylon/kuningan M3×6 mm + baut M3×8 mm stainless + mur/ring.
- 1× Membran vent akustik ePTFE hidrofobik (`Ø8–10 mm`) + 1× O-ring karet (`ID 14 mm × CS 2 mm`) untuk port `MIC-0M`.
- 1× Kaca/akrilik bening `2 mm` (`22 × 22 mm`) + sealant silikon netral untuk jendela lensa `OV5640`.
- 2× Strap velcro `12 mm` untuk mengunci baterai/powerbank pada tray.

### 4.2 Protokol Uji Pengaruh Vent / Casing pada Respons Akustik (`BELUM DIUJI`)
Sebelum dan sesudah `INMP441` dimasukkan ke dalam port `MIC-0M` / kepala eksternal dengan membran ePTFE:
1. Lakukan pengukuran pembanding dengan stimulus nada (`250 Hz, 500 Hz, 1 kHz, 2.5 kHz, 5 kHz, 8 kHz`) dan pink noise pada jarak & posisi identik terhadap SLM acuan.
2. Catat pergeseran level (insertion loss, dB) di setiap frekuensi. Target desain: deviasi `< ±1.0 dB` pada `250 Hz – 4 kHz` dan `< ±2.0 dB` pada `5 – 8 kHz`.
3. Jika membran atau saluran terlalu panjang menimbulkan puncak/cekungan resonansi > `2 dB`, perpendek saluran akustik (`L ≤ 4 mm`, `Ø ≥ 4 mm`) atau ganti jenis membran ePTFE dengan porositas lebih tinggi.
