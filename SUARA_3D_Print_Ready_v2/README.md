# SUARA ESP32-S3 v2 — Folder Model 3D Siap Print & Ter-Audit

Semua file di folder ini (`SUARA_3D_Print_Ready_v2/`) adalah revisi **v2** yang sudah memperbaiki seluruh temuan audit v1, diverifikasi **100% Watertight 2-Manifold (`non_manifold_edges = 0`)**, **0.000 mm³ tabrakan antar komponen**, skala **1 unit = 1 mm**, dan seluruh 5 part cetak sudah diposisikan **rata di `Z = 0.000 mm` (tanpa support)** dalam format **`.OBJ`** sekaligus **`.STL` (binary)** sehingga bisa langsung di-*drag-and-drop* ke Cura, PrusaSlicer, OrcaSlicer, atau Bambu Studio.

---

## 1. Isi Folder (Semua File Jelas & Terstruktur)

### A. 5 Part Casing Siap 3D Print (`.STL` & `.OBJ`, Rata di `Z = 0`, Tanpa Support)
| No | File Siap Print (`.stl` & `.obj`) | Dimensi (mm) | Volume (cm³) | Segitiga | Watertight | Orientasi & Fungsi |
|---:|---|---:|---:|---:|:---:|---|
| 1 | `01_PrintReady_Base_Enclosure` | `74.0 × 102.0 × 26.0` | 45.73 | 12,396 | **PASS** | Alas rata `Z=0`. Dudukan & rel ESP32-S3, slot dudukan cradle OV5640 + *rain hood* depan (`-Y`), ruang GPS NEO-6M opsional, Dual USB-C belakang (`+Y`), slot MicroSD samping (`+X`), boss tripod `1/4"-20` bawah (`-Z`), 4× boss M3 sudut |
| 2 | `02_PrintReady_Top_Lid` | `74.0 × 102.0 × 14.4` | 29.43 | 6,884 | **PASS** | Dibalik rata `Z=0`. Tutup atas dengan *alignment skirt* (`+0.20 mm` clearance), 4× *countersink* M3 sudut, 2× boss *heat-set insert* M3 (`X = +11.5 ± 13.0 mm`) + lubang kabel I2S `8×8 mm` yang presisi `0.000 mm` dengan *flange* Mic Wand, visor atas kamera, dan lubang pin `BOOT`/`RST` |
| 3 | `03_PrintReady_Mic_Wand` | `34.0 × 20.0 × 80.0` | 16.24 | 1,088 | **PASS** | Berdiri rata `Z=0` *(pakai brim 4 mm)*. *Flange* baut `34×20×4 mm` (2× lubang M3 `Ø3.5 mm` di `X = ±13.0 mm`), tiang silinder *low-diffraction* `Ø18.0 mm`, saluran kabel `Ø8.0 mm`, cawan PCB INMP441 `Ø14.5 mm` (`+0.20 mm` radial clearance untuk PCB `Ø14.1 mm`) |
| 4 | `04_PrintReady_Mic_Acoustic_Cap` | `18.0 × 18.0 × 9.0` | 0.85 | 896 | **PASS** | Muka atas rata `Z=0`. Tutup *slip-fit* port akustik `Ø6.0 mm` bebas halangan dengan *chamfer* anti-difraksi; diameter luar `Ø18.0 mm` pas langsung untuk *foam windscreen* 60–90 mm |
| 5 | `05_PrintReady_OV5640_Camera_Cradle` | `29.6 × 9.8 × 28.4` | 3.26 | 188 | **PASS** | Rata `Z=0`. *Drop-in bracket* penjepit PCB OV5640 (`25×24 mm`) di belakang jendela optik depan `-Y` dengan celah pita FFC di bagian belakang (tanpa lem) |

*Estimasi total pemakaian filamen 5 part ≈ **95.5 cm³ (~115–125 gram PETG/PLA+)**; semua part muat sekaligus di bed ≥ `180 × 180 mm` (Ender 3, Bambu A1 Mini, Prusa MK4).*

### B. File Assembly, Audit & Visual Referensi
- `SUARA_v2_Complete_Assembly.obj` (+ `SUARA_v2.mtl`) — Assembly lengkap berwarna (5 part casing + seluruh hardware pada koordinat nyata) untuk inspeksi di Blender / FreeCAD / Fusion 360.
- `SUARA_v2_Hardware_Only.obj` — Model hardware saja (ESP32-S3, OV5640, GPS NEO-6M opsional, INMP441) pada koordinat penempatan nyata.
- `SUARA_v2_3D_Preview.png` — Render 3D 4-panel (Complete Assembly, Exploded View, Audited Hardware, dan 3D-Print Build Plate).
- `SUARA_v2_Component_Placement_Map.png` — Blueprint 2D penempatan komponen (Tampak Atas + Tampak Samping + Ringkasan Audit).
- `CAD_AUDIT_REPORT.md` & `CAD_AUDIT_REPORT.json` — Laporan audit lengkap (topologi watertight, clearance antar komponen, kesesuaian lubang baut, dan cek kaliper sebelum produksi).
- `generate_suara_v2_cad.py` — Generator parametrik & validator otomatis.

---

## 2. Pengaturan Slicer yang Disarankan
- **Filamen:** **PETG** atau **ASA** (outdoor/tahan panas) atau **PLA+** (uji meja).
- **Nozzle / Layer:** `0.4 mm` nozzle, **`0.20 mm` layer height** (`0.16 mm` opsional untuk Part 03 & 04).
- **Walls / Infill:** **3–4 perimeters**, **20% Gyroid infill**.
- **Supports:** **OFF (0 support)** untuk semua 5 part.
- **Bed Adhesion:** Aktifkan **4 mm Outer Brim** khusus untuk `03_PrintReady_Mic_Wand` (tinggi 80 mm).

---

## 3. Daftar Baut & Komponen Mekanik (BOM)
- `4×` Baut **M3 × 12 mm** (mengunci Top Lid ke Base)
- `2×` Baut **M3 × 10 mm** (mengunci Flange Mic Wand ke Top Lid)
- `6×` **M3 × 5 mm Brass Heat-Set Insert** (`4×` di sudut Base, `2×` di boss Mic Wand pada Top Lid)
- `1×` **1/4"-20 UNC Brass Heat-Set Insert** (dipasang di boss tengah bawah Base untuk tripod kamera standar)
- `1×` Cincin busa/silikon tipis di belakang PCB INMP441 di dalam cawan ujung Mic Wand (mencegah kebocoran akustik rongga belakang)
- `1×` *Foam windscreen* `60–90 mm` (diselipkan langsung ke ujung Mic Wand `Ø18 mm` untuk pengukuran outdoor)

---

## 4. Urutan Perakitan Singkat
1. Pasang `6×` *heat-set insert* M3 dan `1×` *insert* tripod `1/4"-20` menggunakan solder bersuhu ~220–240 °C.
2. Masukkan PCB **OV5640** ke dalam `05_PrintReady_OV5640_Camera_Cradle`, lalu selipkan ke rel depan Base (`-Y`) hingga lensa sejajar di jendela optik depan.
3. Dudukkan **ESP32-S3 WROOM N16R8 CAM** di 4 *standoff* kanan-belakang (Dual USB-C menghadap lubang `+Y`, slot MicroSD menghadap `+X`), lalu hubungkan pita FFC 24-pin ke OV5640 (tersedia ruang lengkung FFC **19.0 mm**).
4. *(Opsional)* Pasang **GPS NEO-6M** di ruang kiri (`-X`, jarak aman **3.7 mm** dari ESP32-S3, atap plastik polos di atas antena keramik).
5. Masukkan 5–6 kabel I2S INMP441 (`VDD→3V3`, `GND→GND`, `L/R→GND`, **`SCK→GPIO 40`**, **`WS→GPIO 41`**, **`SD→GPIO 1`**; biarkan slot MicroSD kosong saat `GPIO 40` dipakai sebagai `SCK`) melalui lubang kabel `8×8 mm` Top Lid dan saluran `Ø8 mm` `03_PrintReady_Mic_Wand`, pasang INMP441 di cawan ujung wand dengan gasket belakang tipis, lalu tutup dengan `04_PrintReady_Mic_Acoustic_Cap`.
6. Bautkan `03_PrintReady_Mic_Wand` ke Top Lid (`2×` M3×10 mm), lalu tutup dan bautkan `02_PrintReady_Top_Lid` ke Base (`4×` M3×12 mm).
