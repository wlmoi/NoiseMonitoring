# SONOMETRI V1 — Panduan Lengkap, Reproduksi Build/Uji & Matriks Serah Terima

**SONOMETRI V1** adalah node pemantau kebisingan lokal mandiri berbasis satu **ESP32-S3 WROOM N16R8 CAM (`SKU ESP-0100`)** + mikrofon digital **`INMP441`**, diturunkan secara terkendali dari baseline read-only [`ESP32/arduino/SUARA_ESP32S3_V7`](file:///D:/NoiseMonitoring/NoiseMonitoring/ESP32/arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino) tanpa memodifikasi satu byte pun pada folder `ESP32/`.

- **Keluaran reguler**: 1 rekaman setiap **10 detik** (`80` blok × `125 ms` = `480.000` sampel @ `48 kHz`), menyimpan `LAeq,10s (dBA)`, `LZeq,10s (dBZ)`, `dom_hz (Hz / UNKNOWN)`, `sample_count`, timestamp, dan flags validitas/clipping/gap.
- **Tanpa prasyarat server/SBC**: Seluruh pengukuran, penyimpanan riwayat **62 hari** (`535.680` rekaman), tampilan OLED, dan ekspor CSV Web lokal berjalan langsung pada satu ESP32-S3.
- **Zero raw PCM & zero 1/3-octave logging**: Tidak merekam audio mentah, array 1/3 oktaf, maupun ringkasan 60 detik (gap B200 dicatat eksplisit di [`STANDARDS_MATRIX.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/STANDARDS_MATRIX.md)).

---

## 1. Indeks Artefak & Direktori `SONOMETRI/`

| Kategori | File / Direktori | Deskripsi |
|---|---|---|
| **Audit & Asumsi** | [`BASELINE_MAP.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/BASELINE_MAP.md) | Inventaris penuh folder read-only `ESP32/`, versi core/FQBN, keputusan pakai/adaptasi/referensi |
| | [`ASSUMPTIONS.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/ASSUMPTIONS.md) | Pemisahan tegas `FAKTA`, `ASUMSI REVERSIBEL`, dan `BLOCKER FISIK` |
| **Kontrak Data & DSP** | [`DATA_FORMAT.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/DATA_FORMAT.md) | Spesifikasi biner little-endian `SNM1 v1` (`40 B hdr + 60×14 B + 4 B CRC32 = 884 B`), sentinel & CSV |
| | [`DSP_MATEMATIS.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/DSP_MATEMATIS.md) | Persamaan lengkap tiap tahap (`r[n]→s[n]→x[n]→x_h[n]→p_z/p_A→LAeq/LZeq→X[k]`), koefisien SOS, protokol SLM |
| | [`examples/sonometri_10s_synthetic_example.csv`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/examples/sonometri_10s_synthetic_example.csv) | Contoh CSV 10 s sintetis berlabel (siap impor spreadsheet) |
| | [`examples/sonometri_trace_125ms_synthetic_example.csv`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/examples/sonometri_trace_125ms_synthetic_example.csv) | Contoh CSV trace diagnostik 125 ms berlabel |
| **Storage 62 Hari** | [`STORAGE_BUDGET.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/STORAGE_BUDGET.md) | Anggaran kapasitas (`B/MB/MiB/GB`), perbandingan `14 B` vs `16 B` vs `96 B`, tanpa SD vs SD 32 GB |
| | [`tools/storage_budget_calc.py`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/tools/storage_budget_calc.py) | Kalkulator reproducible → [`evidence/storage_budget_calc.json`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/storage_budget_calc.json) |
| | [`tools/storage_replay_62d.py`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/tools/storage_replay_62d.py) | Replay 536.880 rekaman (wrap, 4 restart, lompatan UTC, 800 fault SD) → [`evidence/storage_replay_62d_report.json`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/storage_replay_62d_report.json) |
| **Firmware & Build** | [`firmware/SONOMETRI_V1/SONOMETRI_V1.ino`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/firmware/SONOMETRI_V1/SONOMETRI_V1.ino) | Sketch utama dual-core FreeRTOS + `sonometri_pins.h`, `types.h`, `codec.h`, `dsp.h`, `storage.h`, `oled.h`, `web_ui.h` |
| | [`tools/build_sonometri.ps1`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/tools/build_sonometri.ps1) | Build terpisah Profil A (`no_sd`) & Profil B (`with_sd`) ke `SONOMETRI/build/` (tanpa flash) |
| **Uji Host DSP** | [`tools/test_dsp_and_codec_cpp.cpp`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/tools/test_dsp_and_codec_cpp.cpp) | Unit test native C++17 langsung ke header firmware → [`evidence/cpp_host_unit_tests.txt`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/cpp_host_unit_tests.txt) |
| | [`tools/dsp_reference_verify.py`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/tools/dsp_reference_verify.py) | Verifikator independen Python/SciPy → [`evidence/dsp_host_test_results.csv`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/dsp_host_test_results.csv) |
| **Hardware, BOM & CAD** | [`HARDWARE_AND_MIC_MODES.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/HARDWARE_AND_MIC_MODES.md) | Audit GPIO, penyelesaian konflik `GPIO40→42`, head diferensial LVDS `1m/10m`, cek baseboard 38-pin daya mati |
| | [`BOM_SHOPEE.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/BOM_SHOPEE.md) | 6 kandidat Shopee + komponen LVDS/mekanik (tanpa harga/stok fiktif, tanpa checkout) |
| | [`CAD_MECHANICAL.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/CAD_MECHANICAL.md) | Opsi box bergasket + tray 3D vs custom print, BOM mekanik, target IP54 |
| | [`cad/generate_sonometri_cad.py`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/cad/generate_sonometri_cad.py) | Generator 4 STL 1:1 mm (`internal_tray`, `mic0m_vent_cap`, `strain_relief_collar`, `mic_head_housing`) |
| **Diagram & Jejak Kode** | [`docs/diagrams/index.html`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/docs/diagrams/index.html) | Hub offline 8 diagram (100% tanpa CDN) + [`SONOMETRI.drawio`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/docs/diagrams/SONOMETRI.drawio) + 8× `.svg/.png/.html` |
| | [`FLOW_TRACE.csv`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/FLOW_TRACE.csv) | Matriks jejak 25 ID operasional + 4 ID hardware lintas diagram, kode & tes |
| | [`tools/check_flow_trace.py`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/tools/check_flow_trace.py) | Pemeriksa otomatis verbatim 2-arah → [`evidence/flow_trace_check.txt`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/flow_trace_check.txt) |
| **Standar** | [`STANDARDS_MATRIX.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/STANDARDS_MATRIX.md) | Pemetaan IEC 61672-1/-2/-3, 60942, 60529, 61010-1, 61326-1, catatan IEC 61260 & gap B200 |

---

## 2. Langkah Reproduksi Host & Kompilasi (Windows PowerShell)

Seluruh langkah di bawah berjalan lokal tanpa memodifikasi `ESP32/` dan tanpa mem-flash board:

```powershell
# 1. Kompilasi kedua varian firmware SONOMETRI_V1 (NO upload)
powershell -ExecutionPolicy Bypass -File D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\tools\build_sonometri.ps1

# 2. Kompilasi & jalankan unit test native C++17 langsung pada header firmware
C:\msys64\mingw64\bin\g++.exe -std=c++17 -O2 -Wall -Wextra D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\tools\test_dsp_and_codec_cpp.cpp -o D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\build\test_dsp_and_codec_cpp.exe -lm
D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\build\test_dsp_and_codec_cpp.exe

# 3. Jalankan verifikator DSP independen Python/SciPy
python D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\tools\dsp_reference_verify.py

# 4. Jalankan kalkulator anggaran & replay storage 62 hari (536.880 rekaman)
python D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\tools\storage_budget_calc.py
python D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\tools\storage_replay_62d.py

# 5. Regenerasi 4 berkas STL CAD 1:1 mm
python D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\cad\generate_sonometri_cad.py

# 6. Regenerasi 8 diagram & verifikasi 2-arah FLOW_TRACE.csv <-> SONOMETRI.drawio <-> kode C++
python D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\tools\generate_diagrams.py
python D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\tools\check_flow_trace.py
```

---

## 3. Protokol Uji Bench Hardware (Saat Board, Izin Flash & SLM Acuan Tersedia)

1. **Uji Daya Mati Sebelum Flash**: Cek kontinuitas slot microSD (`38/39/40`), cek `GPIO42` bebas, dan cek baseboard 38-pin (`5V/3V3/GND` tanpa hubung singkat) sesuai [`HARDWARE_AND_MIC_MODES.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/HARDWARE_AND_MIC_MODES.md).
2. **Skenario Tanpa SD & Tanpa Internet (Profil A, `no_sd`)**: Flash `SONOMETRI/build/no_sd/SONOMETRI_V1.ino.bin`, sambung HP ke SoftAP `SONOMETRI-ESP32S3`, jalankan perekaman **10 menit** (`600 s` = `4.800` blok, `60` rekaman reguler, `28.800.000` sampel), lakukan `POST /api/flush`, unduh `/api/export/10s.csv`, lalu verifikasi `sample_count`, `record_id`, `LAeq,10s`, `LZeq,10s`, dan `dom_hz`.
3. **Skenario Dengan SD, Kamera & Wi-Fi Aktif (Profil B, `with_sd`)**: Setelah `SCK` dipindah ke `GPIO42`, uji tulis-baca SD, lepas/pasang kembali kartu secara aman (saat daya mati / simulasi penuh), restart board, dan cocokkan pasangan `record_id` identik antara LittleFS, microSD, OLED, dan ekspor CSV HP.
4. **Skenario Mode Mikrofon (`MIC-0M`, `MIC-1M`, `MIC-10M`) & SLM Acuan**: Uji terpisah tiap profil dengan minimal 3 ulangan per titik PoC pada jendela setara (`LAeq,10s`) terhadap SLM acuan terkalibrasi; laporkan bias, repeatability, galat maks, noise floor, drift, dan clipping.

---

## 4. Matriks Verifikasi Per Fitur (Audit Source / Kompilasi / Host / Board / Standar)

| No | Fitur / Subsistem | Kriteria Penerimaan | Expected | Actual (Bukti Tersimpan) | Lapisan Verifikasi | Status |
|---|---|---|---|---|---|---|
| 1 | **Integritas Baseline Read-Only (`ESP32/`)** | Tidak ada perubahan di `ESP32/`; V7 terkompilasi terpisah | `git status` bersih di `ESP32/`; build V7 exit 0 | `ESP32/` 0 ubah; V7 compile `1,285,055 B` (40%) ([`phase1_baseline_compile.txt`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/phase1_baseline_compile.txt)) | Audit Source & Kompilasi | **LULUS** |
| 2 | **Pinout Dual-Profil & Anti-Konflik (`GPIO40/42`)** | `static_assert` lulus di `SDMMC=0` & `SDMMC=1`, zero pin reserved/strapping | Kedua profil compile bersih | Variant A (`no_sd`): `1,101,711 B` (35%); Variant B (`with_sd`): `1,172,031 B` (37%) ([`firmware_compile_no_sd.txt`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/firmware_compile_no_sd.txt), [`firmware_compile_with_sd.txt`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/firmware_compile_with_sd.txt)) | Audit Source & Kompilasi | **LULUS** |
| 3 | **DSP Unpack, DC, HPF14, A/Z SOS & Energi 10 s** | Toleransi pre-declared lulus di C++17 firmware & Python/SciPy independen | `1 Pa=93.98 dB`, `-6.02 dB`, `67.40 dB`, `AW<=0.05 dB` | C++17: **15/15 PASS** ([`cpp_host_unit_tests.txt`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/cpp_host_unit_tests.txt)); Python: **15/15 LULUS**, max AW err `0.0043 dB` ([`dsp_host_test_results.csv`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/dsp_host_test_results.csv)) | Uji Host (Sintetis) | **LULUS** |
| 4 | **Dominan Hz 10 s (FFT 4096) & Penolakan Broadband** | Nada `1/2.5/5 kHz` & multi-tone akurat ≤ 1 bin; white/pink/silence → `UNKNOWN (0xFFFF)` (bukan `0 Hz`) | `±12 Hz`, broadband=`0xFFFF` | `1000/2500/5000 Hz` tepat (`0.18 Hz` err Python), multi-tone=`2500 Hz`, white/pink/DC/floor=`0xFFFF` | Uji Host (Sintetis) | **LULUS** |
| 5 | **Interval Parsial & Tanpa Zero-Fill** | 3.5 s (`168.000` sampel) ditandai `PARTIAL`, level akurat tanpa zero-fill | `N=168000`, `PARTIAL=1`, `80.00±0.25 dB` | `N=168000`, `LA=80.00 dBA`, `flags=0x63` (`T_PARTIAL_NO_ZEROFILL`) | Uji Host (Sintetis) | **LULUS** |
| 6 | **Format Biner `SNM1 v1` (14 B) & Anggaran 62 Hari** | Muat pada LittleFS efektif (`8.676 MiB`) tanpa ganti partisi, serialisasi LE eksplisit + CRC32 | `<= 9,097,216 B` untuk 535.680 rec | `7,892,352 B` (`7.527 MiB`), margin `+1.149 MiB` (`71.35 hari`); CRC32 pass/reject ([`storage_budget_calc.json`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/storage_budget_calc.json)) | Uji Host (Kalkulator & Codec) | **LULUS** |
| 7 | **Replay 62 Hari (536.880 Rec) + Restart + Fault SD** | Wrap FIFO, 4 restart, lompatan UTC, 800 fault SD, 0 duplikat ID, 100% CRC32 | `536,880` rec dedup SD, `8,928` slot LFS valid | LFS `8,928` slot valid, SD `536,880` rec kontinu 0 duplikat ([`storage_replay_62d_report.json`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/storage_replay_62d_report.json)) | Uji Host (Replay) | **LULUS** |
| 8 | **Paket 8 Diagram Editorial + Hub Offline + `.drawio`** | 8 halaman editable + `.svg/.png/.html` + `index.html` offline, 0 teks terpotong | 8 set lengkap, zero CDN | `SONOMETRI.drawio` (8 hal) + 8× SVG/PNG/HTML + `index.html` terverifikasi visual | Audit Artefak & Visual | **LULUS** |
| 9 | **Traceability 2-Arah Diagram ↔ Kode ↔ `FLOW_TRACE.csv`** | 100% verbatim match, 0 duplikat, 0 anchor yatim | 0 error | **25/25 ID operasional + 4 ID hardware**, 0 error ([`flow_trace_check.txt`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/flow_trace_check.txt)) | Audit Otomatis (`check_flow_trace.py`) | **LULUS** |
| 10 | **CAD Mekanik 1:1 mm & BOM Shopee** | 4 STL valid 1:1 mm, BOM 6 URL tanpa harga/stok fiktif | 4 STL binary + manifest | 4 STL dihasilkan (`cad_manifest.json`), dimensi diberi label `PROVISIONAL` | Audit Desain / Generator | **LULUS (PROVISIONAL)** |
| 11 | **Uji Board Fisik 10 Menit (Tanpa/Dengan Cam+WiFi+SD)** | 4.800 blok / 60 rec / 28.800.000 sampel cocok lintas LFS/SD/Web/OLED | Identik lintas media | Belum dijalankan (flash & akses board fisik tertunda izin/hardware) | Uji Board Fisik | **BELUM DIUJI** |
| 12 | **Link Mikrofon Eksternal `MIC-1M` & `MIC-10M`** | Pola bit, osiloskop timing 3.072 MHz, perbandingan SLM acuan | Stabil tanpa bit-slip | Rancangan LVDS & anggaran timing selesai; hardware belum dirakit | Uji Board / Hardware | **BELUM DIUJI** |
| 13 | **Konsistensi Akustik SLM Acuan & Kalibrator IEC 60942** | ≥ 3 ulangan/titik PoC pada jendela setara (`LAeq,10s`) | Bias & repeatability terukur | Alat SLM acuan & kalibrator belum tersedia pada sesi ini | Uji Akustik / Standar | **BELUM DIUJI** |
| 14 | **Soak Fisik 62 Hari & Verifikasi Casing IP54 (IEC 60529)** | Uji tahan flash/SD nyata & uji tisu kering + akustik vent ePTFE | Tanpa korup / tanpa rembes | Baru terbukti di host replay (bukan soak fisik) & CAD provisional | Uji Lingkungan / Standar | **BELUM DIUJI** |
