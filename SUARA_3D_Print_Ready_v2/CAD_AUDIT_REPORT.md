# SUARA ESP32-S3 v2 — Laporan Audit 3D CAD & Penempatan Komponen

Tanggal Audit: **2026-12-03** · Generator: `generate_suara_v2_cad.py` · Bukti JSON: `CAD_AUDIT_REPORT.json`

## 1. Perbandingan Audit v1 → Perbaikan di v2

| Temuan Audit v1 (`ESP32/hardware_cad/`) | Perbaikan Terverifikasi di v2 (`SUARA_3D_Print_Ready_v2/`) | Status |
|---|---|---|
| Arah OV5640 menghadap `+Z` (langit) saat tripod di `-Z` | OV5640 dipindah ke **dinding depan (`-Y`) menghadap horizontal ke jalan** lengkap dengan *sun/rain hood* 6 mm dan `05_PrintReady_OV5640_Camera_Cradle` penjepit tanpa lem | **FIXED & VERIFIED** |
| Flange Mic Wand bundar `Ø23 mm` tanpa lubang baut, tidak sejajar lubang Base (`±12.8 mm`) | Mic Wand kini memiliki *flange* persegi `34×20×4 mm` terintegrasi dengan **2× lubang M3 (`Ø3.5 mm`) di `X = ±13.0 mm`** yang sejajar **`0.000 mm`** terhadap 2× boss insert M3 pada Top Lid | **FIXED & VERIFIED** |
| Mic Wand memanjang di `+Y` berisiko mengganggu jalur USB-C | Mic Wand dipasang **vertikal ke atas (`+Z`, tinggi 80 mm)** di Top Lid — bebas 100% dari FOV kamera depan (`-Y`), bebas dari Dual USB-C belakang (`+Y`), dan simetris untuk respon omnidireksional | **FIXED & VERIFIED** |
| Belum ada ruang khusus modul GPS NEO-6M opsional | Tersedia ruang khusus kiri (`36.2×26.0×12.2 mm`) dengan jarak aman `3.70 mm` dari ESP32-S3 dan atap plastik bebas logam untuk antena keramik GPS | **FIXED & VERIFIED** |

---

## 2. Audit Topologi Mesh & Kesiapan 3D Print (5/5 PASS)

| Part | Dimensi (mm) | `Z_min` (mm) | Segitiga | Degenerate | Non-Manifold Edges | Volume (mm³) | Status |
|---|---:|---:|---:|---:|---:|---:|:---:|
| `01_PrintReady_Base_Enclosure` | `74.0 × 102.0 × 26.0` | `0.0000` | 12,396 | 0 | **0** | 45,726.1 | **WATERTIGHT PASS** |
| `02_PrintReady_Top_Lid` | `74.0 × 102.0 × 14.4` | `0.0000` | 6,884 | 0 | **0** | 29,433.3 | **WATERTIGHT PASS** |
| `03_PrintReady_Mic_Wand` | `34.0 × 20.0 × 80.0` | `0.0000` | 1,088 | 0 | **0** | 16,235.6 | **WATERTIGHT PASS** |
| `04_PrintReady_Mic_Acoustic_Cap` | `18.0 × 18.0 × 9.0` | `0.0000` | 896 | 0 | **0** | 848.8 | **WATERTIGHT PASS** |
| `05_PrintReady_OV5640_Camera_Cradle` | `29.6 × 9.8 × 28.4` | `0.0000` | 188 | 0 | **0** | 3,256.8 | **WATERTIGHT PASS** |

---

## 3. Audit Penempatan Komponen & Clearance 3D (6/6 Pasangan = 0.000 mm³ Tabrakan)

| Pasangan Komponen | Volume Irisan (mm³) | Jarak Minimum 3D (mm) | Status |
|---|---:|---:|:---:|
| `ESP32_S3_N16R8_CAM` vs `GPS_NEO6M_Optional` | **0.0000** | `3.70 mm` | **PASS** |
| `ESP32_S3_N16R8_CAM` vs `OV5640_Camera` | **0.0000** | `19.00 mm` *(ruang lengkung FFC)* | **PASS** |
| `ESP32_S3_N16R8_CAM` vs `INMP441_MEMS_Mic` | **0.0000** | `93.60 mm` *(isolasi RF & termal)* | **PASS** |
| `GPS_NEO6M_Optional` vs `OV5640_Camera` | **0.0000** | `26.00 mm` | **PASS** |
| `GPS_NEO6M_Optional` vs `INMP441_MEMS_Mic` | **0.0000** | `94.20 mm` | **PASS** |
| `INMP441_MEMS_Mic` vs `OV5640_Camera` | **0.0000** | `87.65 mm` *(bebas FOV kamera)* | **PASS** |

### Pemeriksaan Kritis Mekanik Tambahan
- **Keselarasan Baut Mic Wand ↔ Top Lid:** galat posisi pusat = **`0.0000 mm`** (`X = -1.5 mm` & `+24.5 mm`, `Y = +12.0 mm`).
- **Clearance Pin Header Bawah ESP32-S3 ↔ Lantai Base:** **`+1.20 mm`** (`Z_pin = 3.8 mm` vs `Floor = 2.6 mm`).
- **Clearance Radial PCB INMP441 (`Ø14.1 mm`) ↔ Cawan Mic Wand (`Ø14.5 mm`):** **`+0.20 mm`** per sisi (*slip-fit* cetak FDM).
- **Clearance Tutup Akustik (`Ø16.5 mm`) ↔ Bibir Wand (`Ø16.2 mm`):** **`+0.15 mm`** per sisi.

---

## 4. Pemeriksaan Fisik Sebelum Cetak Massal (Disarankan dengan Kaliper)
1. **Panjang PCB ESP32-S3-CAM fisik:** Rel internal didesain untuk `63.5 × 28.0 mm` (dari `Hardware/Dimensi Komponen.xlsx`); jika varian ESP-0100 kamu berukuran `57.0 mm`, cukup tambahkan ganjalan busa 6 mm di sisi depan rel atau ubah `ESP_L` di `generate_suara_v2_cad.py` lalu jalankan ulang.
2. **Panjang pita FFC OV5640:** Ruang belakang kamera ke tepi depan ESP32-S3 adalah `19.0 mm` — cocok langsung untuk OV5640 FFC standar (`≥ 50 mm` fleksibel). Jika memakai OV5640 pita sangat pendek (`21 mm` kaku), periksa radius tekuk sebelum mencetak.
3. **Sumber Daya Outdoor:** Casing v2 (`74×102×38 mm`) ditenagai melalui port **Dual USB-C belakang (`+Y`)** (kabel ke powerbank eksternal / adaptor 5 V). Baterai internal `112×66×24 mm` sengaja diletakkan di luar casing agar bobot tripod seimbang dan panas baterai tidak memengaruhi mikrofon.
4. **Status Lingkungan:** Casing cetak 3D adalah prototipe **`IEC 60529 NOT_VERIFIED`** — tambahkan silikon gasket pada sambungan tutup & gunakan *windscreen* untuk pemakaian luar ruang.
