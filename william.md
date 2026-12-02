# SUARA ESP32-S3 Bring-Up & Engineering Log (`william.md`)

*2026-11-29. Standalone ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100) acoustic instrumentation migration, real-silicon bring-up, Wi-Fi/Web UI deployment, and INMP441 I2S hardware diagnosis.*

---

## 1. Current Status (2026-11-29, 20:45 WIB)

- **Standalone ESP32-S3 Firmware (`ESP32/`) — Built, Flashed & Live Verified on Silicon (`COM10`):**
  - Target hardware verified on real silicon: `ESP32-S3 (QFN56) rev v0.2`, **16 MiB QIO Flash @ 80 MHz**, **8 MiB Octal PSRAM (AP_3v3) @ 80 MHz (`SPI SRAM memory test OK`)**, **240 MHz**, MAC `28:84:85:8c:02:f0`.
  - Built with **ESP-IDF v5.3.2** (`xtensa-esp32s3-elf-g++ 13.2.0`) — **0 errors, 0 warnings** (`suara_esp32s3.bin` ≈ **1.59 MiB**, ~62% of 4 MiB `ota_0` free).
  - Runs 100% standalone on ESP32-S3 (no Raspberry Pi, no runtime Python/Streamlit, no browser-side acoustic math).
  - **20 / 21 Acceptance Gates PASS** (all software, DSP metrology, platform, Web UI, host C++17, and ESP-IDF target build gates passed; Gate G21 physical acoustic calibration & accredited Class 1 conformity remain pending working microphone & reference calibrator).
  - **Metrology classification:** **IEC 61672 Class 1 Design Target** (not IEC Class 1 certified).
- **Wi-Fi Mobile Hotspot & Embedded Web Dashboard — LIVE & WORKING:**
  - Auto-connects on boot to laptop 2.4 GHz Mobile Hotspot (`William A_DESKTOP-3S5LN80 1745`, RSSI `-13` to `-21 dBm`, DHCP IP `http://192.168.137.130/`) with SoftAP fallback (`SUARA-ESP32S3-AP` / `192.168.4.1`).
  - Embedded standalone Web UI packed into a **2-request single-bundle** (`/` with inline CSS + `/bundle.js`, **51.29 KiB gzipped**, zero CDN, zero client-side acoustic calculations).
  - Windows Desktop launcher created: `ESP32/SUARA_Control_Center.bat` + `ESP32/suara_hotspot_connect.ps1` + `ESP32/suara_open_dashboard.ps1`.
- **OV5640 Camera:** Not attached during initial audio bring-up; firmware handles gracefully as `CAMERA_UNAVAILABLE` (`Errors: 0`, zero crashes).
- **Hardware Blocker — INMP441 Microphone (`NO DATA` / Exact Zeros):**
  - Confirmed on real ESP32-S3 silicon via a **98-candidate I2S Auto-Probe** and live **GPIO electrical scan** (see Section 4 below). Matches the prior finding in `CLAUDE.md` and `Software/sekar.md` (2026-11-23): this INMP441 unit produces exact zeros (`0x00000000`).

---

## 2. What Was Migrated & Fixed (`New_Software.zip` → `ESP32/`)

Original `New_Software.zip` and `New_Software/` were kept unmodified; a read-only audit copy lives in `ESP32/legacy_reference/`.

| Subsystem | Legacy Issue (`New_Software` / `edge.cpp`) | SUARA ESP32-S3 Fix (`ESP32/`) | Verification |
|---|---|---|---|
| **Broadband LAeq / LZeq / LCeq** | Computed by summing 1/3-octave bands | Independent continuous broadband A/C/Z weighting + double-precision energy accumulators (fixed & rolling 1s..1h/session) | `test_dsp_metrology.exe` (12/12 PASS; analytical Leq err `≤ 0.0004 dB`, A/C/Z max err `0.0064 / 0.0022 / 0.0022 dB`) |
| **PCM24 Sensitivity** | Missing 3.0103 dB sine RMS vs peak offset | Exact `-26 dBFS @ 94 dB SPL` conversion verified (`0.000001 dB` error) | Host C++17 golden reference PASS |
| **31-Band 1/3-Octave** | Filter states reset every second (`-1.5 dB` low-band error) | Continuous shared-multirate decimation + 31 SOS Butterworth bands (20 Hz–20 kHz, 63 Hz–8 kHz marked validated) | Worst center error `0.0250 dB`, min 1-oct rejection `48.26 dB` |
| **FFT & Waveform** | Desktop-only / missing | 4096-pt Hann FFT (`CG=0.50`, `ENBW=1.50`, dBFS/SPL/PSD) + peak-preserving min/max waveform over binary WS `0x5355` | Host + live WS verified |
| **Silence / Invalid Data** | Published fake `14.9 dB` / `0 dB` on zeros | Emits `null` / `N/A` + 18-bit `QualityFlags` bitmask (never fabricates readings) | Host + live `/api/metrics` verified |
| **DSP Real-Time Speed** | Initial 64-bit `double` biquads took `54–93 ms` on Xtensa LX7 | Switched hot biquad/FFT paths to hardware FPU `float32` + ESP-DSP `dsps_biquad_f32_aes3` (accumulators kept `double`) | Regular block dropped to **`6.94 ms / 10.67 ms`** on real ESP32-S3 |
| **Calibration & Uncertainty** | External Python / fixed EQ | On-device Mode A/B/C auto-calibration, bounded 4–8 SOS EQ optimizer (`r < 0.995`, ±6 dB cap), CRC32 NVS persistence + rollback, GUM uncertainty | Mode B `0.0004 dB`, Mode C `1.49 → 0.46 dB` |
| **Edge AI & Vision** | Desktop Python / YOLO | Native Flash-resident C++ Random Forest audio (`23.3 KiB`) & hybrid 160×120 grayscale vision (`13.9 KiB`) + tracker + `TEMPORAL_CORRELATION_ONLY` fusion (`SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`) | Host C++17 + Python parity PASS |
| **Telemetry & Logging** | Raspberry Pi relay | Direct ESP-MQTT preserving all 41 legacy `kebisingan/alat1` keys + v2 schema + CRC32 power-loss journal + PCM24 48 kHz WAV recorder | Host power-loss & schema tests PASS |

---

## 3. Live Silicon Debugging Log (2026-11-29)

| Time | Observation / Issue | Root Cause | Fix Applied |
|---|---|---|---|
| 16:24 | `esptool` couldn't auto-reset `COM9` (`VID_303A&PID_4001`) | Plugged into USB-OTG running legacy TinyUSB CDC app | Switched to `COM10` / ROM Download Mode; flashed cleanly in 9.5 s |
| 16:50 | `selftest` overflowed `telemetry_task` stack & Core 1 WDT triggered | `AudioBlock` on stack + slow 64-bit `double` DSP (`54–93 ms`) | Heap-allocated test blocks, bumped stacks (`12–20 KiB`), optimized DSP to `float32` + ESP-DSP (`6.94 ms`) |
| 17:22 | `SUARA_Control_Center.bat` Option 3 PowerShell `ParserError` | Nested `.bat` → PowerShell → Python quote escaping | Extracted standalone `suara_hotspot_connect.ps1` & `suara_open_dashboard.ps1` (7/7 AST PASS) |
| 17:35 | Browser showed `DISCONNECTED` after flash | `WaveformSnapshot` (8.3 KiB) on `telemetry_task` stack + concurrent WS send | Moved to heap (`std::make_unique`) + serialized WS via `httpd_queue_work()` |
| 19:37 | 17 concurrent asset requests overwhelmed `httpd` (`max_open_sockets=10`) | 15 separate `.js` + CSS + HTML loaded simultaneously | Packed into 2-request bundle (`/` inline CSS + `/bundle.js`, `51.29 KiB` gz, `max_open_sockets=12`) |
| 20:30 | INMP441 still reading exact zeros (`left_peak_abs=0, right_peak_abs=0`) | Fixed GDMA (`dma_frame_num=256`), added `gpio_reset_pin()` to release JTAG (`GPIO 39–42`), ran 98-triplet auto-probe | **0/98 hits**; `GPIO_SCAN` confirmed onboard MicroSD pull-ups on `38/39/40` & dead/unpowered INMP441 |

---

## 4. Hardware Pin Plan & Live `GPIO_SCAN` Findings (ESP32-S3 N16R8 CAM / ESP-0100)

Live electrical scan executed directly on the physical board (`COM10`):
```text
GPIO_SCAN: EXT_HIGH=[4,5,38,39,40] EXT_LOW=[] TOGGLE=[] (others FLOAT)
```
- **`GPIO 4, 5`**: Onboard OV5640 SCCB pull-ups.
- **`GPIO 38, 39, 40`**: Onboard MicroSD 10 kΩ pull-ups (**avoid using `GPIO 40` for INMP441 `WS`!**).
- **`GPIO 26–32`**: Hard-reserved internal 16 MiB SPI Flash.
- **`GPIO 33–37`**: Hard-reserved internal 8 MiB Octal PSRAM (never use!).
- **`GPIO 19, 20`**: Native USB D− / D+.
- **`GPIO 43, 44`**: UART0 TX / RX.
- **`GPIO 0, 3, 45, 46`**: Boot / `VDD_SPI` strapping pins (never pull `GPIO 45` HIGH!).
- **Recommended Clean Floating Pins for INMP441:**
  - `VDD` → `3V3` (**3.3 V ONLY**, never 5 V!)
  - `GND` → `GND`
  - `L/R` → `GND` (Left slot; firmware also auto-detects Right slot)
  - `SCK` → `GPIO 41`
  - `WS` → `GPIO 1`
  - `SD` → `GPIO 42` (firmware enables internal pull-down; add 100 kΩ external pull-down if available)
  - *(Note: current `board_config.h` defaults to `42/40/41` with automatic boot probe; can be switched live without reflashing via terminal command `audio pins 41 1 42` or `audio probe`.)*

---

## 5. Next Hardware Checklist (To Unblock Real Acoustic Measurement)

1. **10-second ESP32 I2S sanity proof:** Unplug `SD` from the INMP441, touch the ESP32 `SD` pin (`GPIO 41` or configured `sd_pin`) to `3V3`, and run `audio raw` in the Web Terminal (`http://192.168.137.130/`). Seeing `0xFFFFFFFF` proves the ESP32-S3 I2S peripheral is 100% healthy.
2. **Verify 3.3 V directly across the INMP441 PCB pads** (`VDD`–`GND`) and confirm header pins are cleanly soldered.
3. **Replace the INMP441 breakout module** (previous board already flagged dead in `CLAUDE.md:18` & `Software/sekar.md`; brief 5 V or solder heat kills INMP441 into permanent `0x00000000` output).
4. **Rewire new INMP441 to clean floating pins (`SCK=41, WS=1, SD=42`)**, run `audio pins 41 1 42` (or `audio probe`), and verify `audio stats` shows `Mic: LIVE`, `0% zeros`, and realistic ambient `~35–55 dBA`.
5. **Physical Calibration (Gate G21):** Calibrate with a reference 1 kHz 94 dB SPL IEC 60942 calibrator or calibrated reference SLM using the embedded Calibration Wizard (Mode B + Mode C).

---

## 6. Quick Reference Commands

```powershell
# One-click Desktop / Project Control Center (Auto-COM, Wi-Fi Hotspot, Flash, Dashboard)
d:\NoiseMonitoring\NoiseMonitoring\ESP32\SUARA_Control_Center.bat

# Manual ESP-IDF v5.3.2 build & flash
cd d:\NoiseMonitoring\NoiseMonitoring\ESP32
.\build.ps1
.\flash.ps1 -Port COM10

# Web Terminal quick diagnostics (http://192.168.137.130/ -> >_ Terminal)
status
audio status
audio raw
audio probe
audio pins 41 1 42
audio test        # Injects 1 kHz 94 dB SPL internal DIGITAL_SELF_TEST
selftest
```

---

## 7. Engineering Audit — Prioritas Apa yang Sebaiknya Dibuat / Diperbaiki Dulu (2026-12-02)

Audit menyeluruh terhadap firmware `ESP32/`, hasil pengujian silicon, desain casing `.obj`, dan subsistem Computer Vision menghasilkan urutan prioritas berikut (jangan mencetak casing final atau mengklaim CV/SLM siap lapangan sebelum P0 & P1 selesai):

| Prioritas | Pekerjaan | Status Saat Ini | Dampak Jika Dilewati |
|---|---|---|---|
| **P0 (Wajib #1)** | **Ganti / perbaiki modul fisik INMP441** dan sambung ke pin bebas pull-up (`SCK=41, WS=1, SD=42`, hindari `GPIO 40` MicroSD pull-up) | **BLOCKER** (0/98 probe hit; cocok dengan catatan `CLAUDE.md:18`) | Tidak ada pengukuran akustik nyata (`LAeq/LZeq/LCeq` = `null`), kalibrasi Mode B/C tidak bisa dijalankan |
| **P0 (Wajib #2)** | **Offload 4096-pt FFT dari Core 1 (`audio_dsp_task`) ke Core 0** | **BLOCKER untuk CV & 100% coverage** (`peak_dsp_ms = 24.18 ms` > `10.67 ms`) | `ResourceGovernor` terkunci di `PRECISION_PROTECTION`, sehingga `visionPolicyAllowsCapture()` **mematikan kamera & CV otomatis** meski OV5640 dipasang! |
| **P0 (Wajib #3)** | **Pasang & uji fisik kamera OV5640** di ESP32-S3 (`camera status`, `/api/camera/frame` BMP preview, cek arus & interferensi audio) | **PENDING HARDWARE** (ESP32 offline & OV5640 belum terpasang) | Belum terbukti driver `esp32-camera` + SCCB `GPIO 4/5` + PSRAM framebuffer berjalan mulus di papan fisik ESP-0100 |
| **P1 (Penting)** | **Revisi desain 3D-print casing v2** sebelum cetak final (lihat Audit Casing Bagian 9) | **v1 `.obj` dibuat & watertight**, perlu 3 revisi mekanik | Orientasi kamera menghadap ke atas saat di tripod, flange Mic Wand belum cocok dengan lubang baut M3 Base |
| **P2 (Lapangan)** | **Kumpulkan dataset lapangan & latih ulang model Audio RF-16 & Vision RF-12** (`ESP32/tools/training/`) | `SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED` | Klasifikasi 4 kelas kendaraan tidak akurat di jalan nyata (sebaiknya pakai mode `PRESENCE_COUNT_ONLY` dulu sampai dilatih ulang) |

---

## 8. Audit & Pengujian Computer Vision (Host C++17 pada Video Lalu Lintas Nyata + Audit Firmware)

### 8.1 Status Pengujian CV Saat Ini

| Lapisan | Status | Bukti Nyata |
|---|---|---|
| **Pipeline C++17 Firmware (`VisionClassifier` + `ObjectTracker` + `SensorFusion`)** | **BEKERJA (Terverifikasi di Host pada Video Nyata)** | Dikompilasi dari source asli `ESP32/components/{vision_classifier,object_tracker}/` (`g++ 14.2.0 -O2`), diuji pada 600 frame video jalan raya nyata (`B200/Traffic-CV/dashboard/validation/`) |
| **Preview Web & API (`/api/camera/frame`, `/api/vision/status`, `/api/vision/config`)** | **TERIMPLEMENTASI** | `suara_app.cpp:911-933` mengenkode 160×120 grayscale ke 8-bit `image/bmp` standar (20.3 KiB) agar tampil langsung di `<img>` browser |
| **Eksekusi Runtime ESP32-S3 + OV5640 Fisik** | **BELUM BEKERJA DI HARDWARE (2 Blocker)** | (1) OV5640 belum terpasang (`CAMERA_UNAVAILABLE`), (2) **`suara_app.cpp:712-717`**: `visionPolicyAllowsCapture()` menolak capture saat `ResourceGovernor == PRECISION_PROTECTION` (dipicu lonjakan FFT `24.18 ms` di Core 1) |

### 8.2 Hasil Pengujian Langsung pada Video Jalan Raya Nyata (`320×240 → 160×120` Grayscale, 10 FPS)

Dua video validasi nyata diuji langsung melalui `VisionClassifier::downsample_2x2()` → `VisionClassifier::process_frame()` (`HYBRID_CLASSIFIED`, `RF-12`) → `ObjectTracker::update()` (ROI `y = 12..120`, garis hitung horizontal `y = 66`):

| Video Nyata (`300 frame`, 30 dtk) | Avg Latency (Host C++) | Max Latency | Frame Terdeteksi | Total Deteksi | Deteksi Stasioner | Peak Active Tracks | Line Crossings (`y=66`) |
|---|---:|---:|---:|---:|---:|---:|---|
| `acevedo0103_00.mp4` | **0.383 ms/f** | 1.199 ms | 164 / 300 (160 confirmed) | 256 | 84 | 5 | `total=3` (`motorcycle=2, car=1`) |
| `magallanes0308_00.mp4` | **0.327 ms/f** | 0.642 ms | 109 / 300 (105 confirmed) | 164 | 33 | 3 | `total=1` (`motorcycle=1`) |

Bukti visual kotak deteksi pada frame nyata tersimpan di `ESP32/evidence/cv_real_video_audit.png`.

### 8.3 Temuan Jujur dari Inspeksi Visual Frame Nyata
1. **Deteksi & tracking kendaraan nyata berjalan:** Pada `acevedo f=77` (mobil hatchback hitam), `magallanes f=100` (mobil bergerak di jalur kanan), dan `magallanes f=265` (mobil hitam di jalur tengah, ditandai jujur `unknown 0.38` saat confidence rendah), segmentasi `bg-sub + edge-scan` dan tracker benar-benar mengunci kendaraan nyata.
2. **False positive pada daun pohon bergoyang (`acevedo f=165`):** Kotak `ID19 motorcycle 0.72` muncul di kanopi pohon karena ROI default mencakup area atas (`y = 12..120`). **Solusi wajib saat deployment:** batasi ROI lewat tab *Traffic Vision* hanya pada badan jalan (hilangkan langit & pepohonan).
3. **Misklasifikasi kelas karena model masih prototipe sintetis (`acevedo f=77`):** Mobil hatchback hitam dilabeli `motorcycle` karena bobot `suara_vision_rf_model.h` berstatus `SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`. **Rekomendasi:** gunakan mode `PRESENCE_COUNT_ONLY` untuk penghitungan kendaraan jujur sebelum retrain dengan crop kamera OV5640 nyata.
4. **Orientasi garis hitung (*counting line*):** Kedua video memiliki arus kendaraan **horizontal (kiri–kanan)** sehingga garis hitung horizontal `y = 66` hanya menangkap sebagian kecil pelintasan; di lapangan garis hitung wajib dipasang **tegak lurus terhadap arah arus kendaraan**.

---

## 9. Audit Desain 3D-Print Casing `.OBJ` (`ESP32/hardware_cad/`)

Folder `ESP32/hardware_cad/` berisi generator parametrik (`generate_suara_cad.py`) dan 5 file `.obj` (+ `.mtl` & `SUARA_ESP32S3_CAD_Preview.png`):
- `SUARA_ESP32S3_Complete_Assembly.obj`, `SUARA_Hardware_Only.obj`
- `SUARA_Casing_01_Base_PrintReady.obj` (`54.0×88.0×24.0 mm`, 7,076 tris, **watertight 2-manifold**, `Zmin=0`)
- `SUARA_Casing_02_TopLid_PrintReady.obj` (`54.0×88.0×14.4 mm`, 5,608 tris, **watertight 2-manifold**, `Zmin=0`)
- `SUARA_Casing_03_MicWand_And_Cap_PrintReady.obj` (Wand `23×23×76 mm` + Cap `18×18×9 mm`, **watertight 2-manifold**, `Zmin=0`)

### Temuan Audit Casing Sebelum Cetak Final (Perlu Revisi v2)
1. **Ketidakcocokan flange baut M3 Mic Wand vs Base Wall:** Dinding `+Y` pada `Base` memiliki lubang baut M3 di `X = ±11.5..14.2 mm`, sedangkan flange bundar `Mic Wand` berjari-jari `11.5 mm` (`Ø 23 mm`) dan belum memiliki lubang baut M3 tembus. **Perbaikan v2:** ubah flange pangkal wand menjadi pelat persegi/oval `34×18 mm` dengan 2 lubang M3 sejajar, atau gunakan leher *press-fit/bayonet* yang pas.
2. **Arah lensa OV5640 vs dudukan tripod `1/4"-20`:** Pada v1, jendela OV5640 menghadap `+Z` (tutup atas) dan tripod di `-Z` (alas), sehingga jika dipasang rata di tripod, kamera menghadap **lurus ke langit**. **Perbaikan v2:** untuk penggunaan tepi jalan (*traffic CV + SLM*), arahkan lensa OV5640 pada dinding depan miring `15°–30°` ke bawah dan pasang Mic Wand tegak lurus/menyamping di luar FOV kamera (atau gunakan *L-bracket* vertikal saat memakai v1).
3. **Kapasitas daya & verifikasi kaliper fisik:** Casing v1 (`54×88×36 mm`) adalah **casing meja bertenaga USB-C** (belum memuat powerbank `112×66×24 mm` atau modul GPS NEO-6M `36.2×26×12.2 mm` dari `Dimensi Komponen.xlsx`). Sebelum mencetak final, ukur ulang dengan kaliper panjang PCB ESP-0100 fisik (`57` vs `63.5 mm`), tinggi pin header, dan panjang kabel pita FFC OV5640.


## 2026-11-30 WIB | Progres SUARA ESP32-S3

Bagian ini mencatat konfigurasi aktif dan menggantikan rujukan pin serta alamat IP di catatan 29 November.

### Konfigurasi aktif

| Komponen | Nilai |
| --- | --- |
| Firmware dan target | SUARA v2.0.0, ESP32-S3 WROOM N16R8 CAM, ESP-IDF v5.3.2 |
| INMP441 | SD/DOUT GPIO1, WS/LRCLK GPIO41, SCLK/BCLK GPIO40. Suplai 3,3 V dan GND bersama. Kanal kanan terdeteksi pada sesi uji. |
| Pemilihan pin | Pin tetap dari board_config.h. Boot tidak berpindah otomatis ke konfigurasi cadangan. |
| Akuisisi dan analisis | 48.000 sampel/detik, FFT 4096 titik (bin 11,72 Hz), jendela Leq serial 1 detik |
| USB | COM10, Arduino IDE 2.3.11 Serial Monitor, 115200 baud nominal |
| Dashboard lokal | http://192.168.137.97/?view=clean, alamat STA dapat berubah |
| Kalibrasi | Mode A Factory Estimate. Pemeriksaan kesiapan tiap 10 detik. Gain belum dikalibrasi dengan referensi SPL. |

### Yang dikerjakan

- Sketch diagnostik Arduino diuji di COM10 menggunakan salinan terpisah. Hasil pengujian awal menunjukkan kedua slot datar. Firmware SUARA dipulihkan setelah tes.
- Firmware SUARA sekarang menampilkan waveform dan log serial secara bersamaan. Live Analyzer menampilkan jendela 10 detik dengan skala otomatis, snapshot 10 detik untuk ditinjau, dan ekspor CSV ringkasan waveform. Snapshot serta log browser berada di sesi tab sampai diekspor.
- Panel Device health membaca struktur /api/resources yang benar. SRAM, PSRAM, waktu DSP, dan beban CPU hasil pengukuran tampil. Pengecekan live menunjukkan overrun DSP, sekitar 14,5 ms dari anggaran 10,67 ms per blok, serta cakupan sekitar 52%.
- Log serial SUARA_1S mencatat LAeq, LZeq, LCeq, puncak FFT dominant_Hz, status mikrofon, dan penanda clipping/gap. Perintah fft status menampilkan puncak dominan. fft peaks menampilkan daftar puncak. Puncak merupakan indikasi FFT dan hasil dengan kehilangan sampel perlu ditandai sebagai diagnostik.
- Uji sine generator sebelumnya belum menunjukkan puncak yang stabil. Pemeriksaan kesiapan kalibrasi terblokir kehilangan sampel; jangan gunakan pembacaan saat ini untuk validasi SPL.

### Berikutnya

Verifikasi puncak FFT terhadap frekuensi generator yang diketahui dengan sinyal stabil. Kurangi kehilangan sampel dan ulangi pengujian sebelum kalibrasi Mode B dengan referensi SPL.


- Verifikasi setelah flash ke partisi aplikasi COM10. Log terminal USB aktual:

```text
FFT size=4096 | bins=2049 | df=11.72 Hz | peaks=8 | dominant=52.82 Hz | quality=FLAGGED
SUARA_1S uptime_ms=44715 seq=1373 LAeq_dBA=52.49 LZeq_dBZ=62.69 LCeq_dBC=54.70 dominant_Hz=70.77 mic=SIGNAL coverage_pct=50.5 clip=0 gap=1
SUARA_1S uptime_ms=45762 seq=1414 LAeq_dBA=52.60 LZeq_dBZ=63.20 LCeq_dBC=55.95 dominant_Hz=26.11 mic=SIGNAL coverage_pct=50.9 clip=0 gap=1
SUARA_1S uptime_ms=46764 seq=1453 LAeq_dBA=53.27 LZeq_dBZ=64.37 LCeq_dBC=57.22 dominant_Hz=19.77 mic=SIGNAL coverage_pct=51.3 clip=0 gap=1
```

## 2026-11-30 WIB | Arsitektur, deployment, dan otomatisasi kalibrasi

### Firmware dan koneksi perangkat

- ESP32-S3 WROOM N16R8 CAM menjalankan SUARA dengan ESP-IDF v5.3.2. INMP441 memakai SD/DOUT GPIO1, WS/LRCLK GPIO41, SCLK/BCLK GPIO40, 3,3 V, dan GND bersama. Sampling 48 kHz, FFT 4096 titik. Pin I2S tetap pada konfigurasi board saat boot.
- Arduino IDE dapat dipakai sebagai Serial Monitor COM10 pada 115200 baud. Log SUARA_1S memuat Leq 1 detik, dominant_Hz, status mikrofon, cakupan, clipping, dan gap. Firmware dashboard dibangun dengan ESP-IDF.
- Dashboard bawaan di http://192.168.137.97 memuat Live Analyzer, waveform 10 detik, review snapshot, CSV, FFT dan pita oktaf, rekaman, kalibrasi, terminal, dan status perangkat. Angka IP dapat berubah. Perintah wifi status menampilkan IP STA terbaru.
- Untuk penggunaan rutin, ESP32 cukup mendapat daya dan Wi-Fi 2,4 GHz yang bisa menjangkau tujuan telemetri setelah endpoint dan kredensial perangkat diprovisikan satu kali. Laptop dan Arduino IDE dipakai untuk setup atau diagnosis. Keduanya tidak diperlukan untuk upload rutin ketika backend berada di server.

### LAN dan internet

| Jalur | Alur | Status |
| --- | --- | --- |
| Dashboard ESP32 | Browser pada Wi-Fi yang sama → HTTP/WebSocket ESP32 | Terverifikasi pada perangkat. Panel lengkap dan waveform tetap di perangkat. |
| Dashboard histori LAN | ESP32 /api/metrics → Node suara-remote di laptop → SQLite → API dan frontend pada IP laptop:8080 | Teruji dengan dua pembacaan aktual ESP32, penyimpanan, dan autentikasi. Koneksi dari perangkat kedua belum diuji. Laptop backend harus menyala. |
| Dashboard internet | ESP32 → Wi-Fi + SNTP → broker MQTTS → subscriber Node yang berjalan terus → SQLite persisten → API HTTPS → frontend | Dukungan firmware dan backend tersedia. Uji MQTT lokal lulus dengan broker simulasi. Broker MQTTS produksi, hostname backend, dan verifikasi dari luar Wi-Fi masih belum tersedia. |

- Backend dan frontend tersedia di [suara-remote](suara-remote/). Backend menyajikan GET /api/measurements, histori hingga tujuh hari, dan menolak permintaan tanpa autentikasi. Frontend menampilkan LAeq, LZeq, LCeq, status koneksi, penanda kualitas, grafik terhadap waktu, serta CSV. Telemetri jarak jauh memakai metrik akustik tanpa waveform mikrofon atau koordinat GPS.
- Jalur LAN memakai [start-lan.ps1](suara-remote/start-lan.ps1). Mode internet memakai akun MQTT ESP32 yang terpisah dari akun pembaca server. Broker harus menggunakan TLS dan sertifikat publik yang valid. Konfigurasi lokal berada di luar Git dan tidak dimuat ke dokumentasi.
- Vercel belum menerima deployment SUARA. Scope akun yang diperiksa mengembalikan 403. Jika dipakai, tempatkan frontend dan bila diperlukan proxy baca HTTPS di Vercel, sementara subscriber MQTT dan SQLite berada di layanan yang berjalan terus. Vercel Functions punya batas durasi dan filesystem tulis sementara. Alternatif arsitektur serverless memerlukan endpoint HTTPS ingest dan penyimpanan persisten eksternal.
- Rujukan Vercel: [batas durasi Functions](https://vercel.com/docs/functions/configuring-functions/duration) dan [filesystem runtime](https://vercel.com/docs/functions/runtimes#file-system-support).

### Mode B otomatis

Di halaman Calibration, pasang dan nyalakan kalibrator akustik 1 kHz. Masukkan level referensinya, 94 atau 114 dB SPL. Centang bahwa kalibrator sudah dipasang, lalu klik Run automatic Mode B. Firmware mengambil jendela estimasi dan validasi terpisah, memeriksa nada, stabilitas, SNR, distorsi, clipping, dan sample loss. Tombol Abort menghentikan percobaan. Jika percobaan gagal atau mencapai 10 detik, profil sebelumnya dipertahankan. Hasil yang lulus aktif pada sesi alat; penyimpanan profil hasil wizard ke NVS belum tersedia di jalur baru ini.

Pemeriksaan kesiapan 10 detik pada Live Analyzer tetap memantau sinyal. Pemeriksaan itu tidak menyetel gain berkala. Nada dari speaker atau sine generator dapat dipakai untuk menguji respons frekuensi; level SPL perangkat kalibrator harus diketahui untuk Mode B.


Verifikasi pada perangkat: firmware Mode B satu tombol berhasil dibangun dan di-flash ke partisi aplikasi. API menolak permintaan tanpa token dan, saat diuji dengan token lokal, menolak permintaan tanpa konfirmasi kalibrator. Profil 1 (Mode A) tetap aktif. Kalibrasi akustik dengan alat referensi belum diuji. Jika tombol mendapat 401, isi token API perangkat melalui Settings di browser lokal.

## 2026-11-30 WIB | Akurasi akuisisi dan prioritas Wi-Fi ESP32

### Temuan dan perubahan DSP

INMP441 diambil pada 48.000 sampel/detik. Jadi DSP punya 10,67 ms untuk memproses 512 sampel sebelum blok berikutnya tiba. Sebelum perubahan, log serial COM10 menunjukkan 15,33 ms dan cakupan 46,2–47,3%. Setelah akumulator energi 31 pita oktaf diubah menjadi penjumlahan berjalan, contoh waktu DSP turun menjadi 12,79–12,93 ms dengan cakupan 52,2–55,3%. Penjumlahan berjalan menghitung `jumlah baru = jumlah sebelumnya + energi masuk - energi keluar`. Koefisien filter, jumlah sampel per blok, penyimpanan jendela 1 dan 60 detik, serta penanda kehilangan sampel tetap dipakai. Uji DSP digital C++ lulus 12/12, termasuk respons 31 pita, kontinuitas, A/C/Z, FFT, dan Mode B.

Nilai tersebut adalah cuplikan diagnostik. `gap=1` masih muncul dan beberapa blok FFT melebihi waktu tipikal. Sampel yang hilang bisa membawa bagian sinyal yang paling keras atau paling senyap sehingga besarnya kesalahan SPL belum diketahui. Untuk menindaklanjuti, ukur waktu tiap tahap DSP dalam blok dengan dan tanpa FFT. Uji alokasi buffer kerja yang sering diakses ke SRAM internal saat kapasitas mencukupi, atau pindahkan komputasi FFT dan diagnostik ke jalur terpisah dengan buffer serta penanda kehilangan data spektral sendiri. Ulangi uji cakupan sebelum menerima hasil kalibrasi.

### Metodologi untuk PPT dan pengujian lab

1. **Periksa akuisisi.** Rekam log `SUARA_1S` sekurangnya 60 detik dengan dashboard aktif. Catat persentase cakupan terendah, jumlah interval `gap=1` dan `clip=1`, serta waktu DSP tipikal dan puncak dari `cpu status`. Ulangi dengan fitur yang digunakan saat pengukuran, misalnya FFT dan perekaman. Target praktis untuk sesi validasi ini adalah `coverage_pct=100`, `gap=0` dan `clip=0` setelah warm-up. Watermark buffer dan selisih penghitung sampel hilang dapat dipakai untuk membedakan lonjakan sesaat yang tertampung dari overrun yang benar-benar membuang data.
2. **Periksa domain waktu dan frekuensi.** Putar sine 196 Hz pada posisi sumber dan volume tetap. Simpan waveform 10 s, log `dominant_Hz` dan screenshot spektrum. Periode nada 196 Hz adalah 5,10 ms. Gunakan pembesaran pada sebagian kecil waveform atau sampel WAV agar beberapa siklus terlihat. Dengan FFT 4.096 titik pada 48 kHz, jarak antarbin adalah 11,72 Hz. Generator dengan SPL tak terukur dapat menguji frekuensi. Validasi level dB SPL memerlukan referensi akustik.
3. **Kalibrasi gain.** Pasang kalibrator 1 kHz dengan level nominal atau level tertera di sertifikat, misalnya 94 dB SPL. Gunakan adaptor yang sesuai dan rapat untuk port mikrofon INMP441. Jalankan Mode B setelah akuisisi lolos langkah 1. Tekanan RMS acuan adalah `p_ref = 20 µPa × 10^(L_ref/20)`, sekitar 1,002 Pa pada 94,0 dB SPL. Gain mengubah amplitudo digital RMS ke Pa. Catat profil, level acuan, hasil validasi firmware, dan pemeriksaan ulang pada akhir sesi. Saat alat kalibrator tidak tersedia, tandai pembacaan sebagai estimasi pabrik.
4. **Validasi independen.** Letakkan SUARA dan sound level meter referensi yang telah dicek di posisi berdekatan, dengan orientasi dan jarak ke sumber setara. Bila gradien ruang signifikan, tukar posisi dan ulangi. Mulai kedua alat pada waktu yang sama dan gunakan `LAeq,60s` untuk keduanya. Ulangi minimal tiga kali per kondisi. Uji beberapa level dan frekuensi, misalnya 250 Hz, 1 kHz dan 4 kHz, lalu gunakan skenario sumber, volume, dan jarak dengan satu parameter berubah setiap seri. Catat kebisingan latar, posisi, volume, waktu, profil kalibrasi, cakupan dan kliping.
5. **Laporkan selisih per pasangan.** Hitung `e_i = LAeq_SUARA,i - LAeq_referensi,i`. Laporkan bias rata-rata `mean(e_i)`, MAE `mean(abs(e_i))`, simpangan baku antarulangan, dan `max(abs(e_i))` per kondisi. Bandingkan kondisi sebelum dan setelah kalibrasi. Contoh ilustrasi, jika referensi 70,0 dBA dan SUARA 71,2 dBA, selisihnya +1,2 dB. Tandai seri yang ada gap atau clipping. Kalibrasi satu titik menentukan gain; pengujian berbagai level dan frekuensi diperlukan untuk mengetahui linearitas dan bentuk responsnya.

Rujukan prosedur acuan: [IEC 60942:2017 untuk sound calibrator](https://webstore.iec.ch/en/publication/30045) dan [IEC 61672-3:2013 untuk uji periodik sound level meter](https://webstore.iec.ch/en/publication/5710). Prosedur di atas untuk validasi prototipe di lab. Akurasi absolut dan kelas instrumen belum ditetapkan.

### Koneksi perangkat

| Prioritas | Profil 2,4 GHz |
| --- | --- |
| 1 | William A_DESKTOP-3S5LN80 1745 |
| 2 | Hotspot Wlmoi |
| 3 | Johanna's S26 |

Saat boot atau ketika sambungan aktif terputus, ESP32 mulai dari prioritas 1. Dengan profil cadangan terpasang, tiap profil dapat dicoba hingga tiga kali sebelum pindah ke profil berikutnya. Setelah semua gagal, ESP32 menunggu 15 detik sebelum kembali ke awal. Sambungan yang sudah mendapat IP dipakai selama masih aktif. SoftAP tetap aktif untuk akses lokal. IP jaringan dapat berubah. Untuk melihat urutan gunakan `wifi profiles`, dan untuk melihat IP serta prioritas aktif gunakan `wifi status` di Arduino Serial Monitor COM10 pada 115200 baud. Profil cadangan diprovisikan melalui USB dan tersimpan di NVS perangkat.


Uji aktual COM10 pada build final:

- Prioritas 1 mendapat IP `192.168.137.97`.
- Prioritas 2 mendapat IP `10.69.254.175` setelah profil 1 diganti sementara di RAM dengan SSID yang sengaja tidak tersedia.
- Prioritas 3 mendapat IP `10.90.182.175` setelah tiga percobaan profil 1 dan tiga percobaan profil 2. Saat itu Hotspot Wlmoi dimatikan dan Johanna's S26 aktif pada kanal 11.
- Setelah reboot, ketiga profil tetap terlihat di `wifi profiles`, prioritas 1 kembali aktif, dan Live Analyzer mengembalikan HTTP 200.

## 2026-12-01 WIB | Persiapan pin Computer Vision ESP32

- Peta GPIO kamera OV5640 dicocokkan dengan `board_config.h` dan tabel sinyal kamera Freenove. Jalur kamera DVP memakai konektor FFC onboard. XCLK GPIO15, PCLK GPIO13, VSYNC GPIO6, HREF GPIO7, SIOD GPIO4, SIOC GPIO5, serta D0–D7 berurutan GPIO11/9/8/10/12/18/17/16. Firmware tidak mengalokasikan GPIO PWDN atau RESET. Revisi PCB dan kontak FFC masih perlu diperiksa pada perangkat fisik.
- Pin aktif yang dipertahankan dalam peta adalah INMP441 SD GPIO1, WS GPIO41, SCK GPIO40 dan GPS UART1 RX GPIO14, TX GPIO2. USB native GPIO19/20 dicadangkan. Slot referensi microSD memakai D0 GPIO40, sehingga SDMMC tetap nonaktif dan kartu dilepas saat uji awal.
- `ESP32/README.md` dan `ESP32/docs/PIN_PLANNING.md` sudah diperbarui agar sesuai dengan peta firmware dan langkah uji `camera status` serta `camera capture`. Lingkup hari ini persiapan pin. Perangkat fisik belum tersedia untuk verifikasi kamera dan FPS. Macro F1 0,8437 adalah angka benchmark prototipe sintetis yang sudah ada. Target Macro F1 0,90 pada data lapangan belum terverifikasi.

Rujukan peta sinyal kamera [Freenove Camera Pin Definitions](https://docs.freenove.com/projects/fnk0102/en/latest/fnk0102/codes/Main/Preface.html#camera).

## 2026-12-01 WIB | Simulasi B200, audit edge vision, dan model FreeCAD

- Traffic CV B200 **30/30 lulus**, termasuk label, evaluasi Macro F1/IoU, WAPE, kecepatan sintetis, tracking, line crossing, latensi framework 50 frame sintetis, dan agregasi. Audio B200 **6/6 lulus** setelah persyaratan audio NumPy 2.2.6 dipenuhi di folder tes terisolasi. Tes awal UI audio gagal karena kombinasi NumPy 1.26 dan PyArrow yang tidak kompatibel. Dua self-check layout program Windows lulus dan kelima skrip Noise-Monitoring lolos parser PowerShell. Layanan hidup perangkat Pi, MQTT, InfluxDB, dan Grafana tidak dipakai untuk simulasi ini.
- Benchmark prototipe edge vision berhasil direproduksi dengan Macro F1 **0,8437**, akurasi **84,38%** dan model **13.904 B** pada 160 sampel test sintetis. Suite host ESP32 lulus **5/6**, termasuk uji classifier, tracker, dan fusion. Satu tes lama masih mensyaratkan ≥17 aset web meski firmware kini membundel aset. Pemeriksaan Node untuk frontend dan decoder WebSocket lulus.
- Audit Xtensa dari build tersedia menunjukkan `process_frame` memakai 10.576 B stack dan `stepVisionFrame` 3.488 B. Total dua frame panggilan 14.064 B melampaui stack task 10.240 B. `vision_fps` belum diukur di runtime, pengaturan web belum tersambung, dan preview grayscale masih berupa byte mentah. Penjelasan metode, memori, rujukan, dan protokol FPS serta Macro F1 dicatat di [Cv_esp32.md](Cv_esp32.md). Tidak ada data lapangan berlabel atau uji FPS perangkat dalam sesi ini.
- [Model FreeCAD](Hardware/SUARA_Edge_Bench/SUARA_Edge_Bench_Assembly.FCStd) dibuat dari STEP nominal V11 dengan mic holder lama sebagai pembanding. Dua revisi fit menghasilkan irisan nominal nol pada pasangan M05/E03 dan M14/M04. Keduanya valid sebagai satu solid setelah file dibuka ulang. Rel dan jalur kabel masih tercantum sebagai hold. [Panduan model](Hardware/SUARA_Edge_Bench/README.md) · [Audit geometri](Hardware/SUARA_Edge_Bench/cad-audit.json) · [Tabel GPIO 0–48](Hardware/SUARA_Edge_Bench/GPIO.md).

## 2026-12-01 WIB | Perbaikan runtime Computer Vision

- Scratch connected components dipindah dari stack ke workspace PSRAM. Audit objek Xtensa menurunkan jumlah stack classifier dan pemanggil dari 14.064 B menjadi 3.792 B, dibanding stack task 10.240 B. Workspace 163.840 B termasuk model background Q6 dan dialokasikan satu kali di external BSS pada ESP32.
- Vision mengecilkan grayscale dari framebuffer kamera tanpa salinan QVGA per frame. Preview HTTP membaca cache BMP 160×120 dan mengembalikan 503 bila tidak ada frame segar. Status melaporkan FPS dari frame selesai, durasi pipeline terakhir, capture errors, geometri, track, dan hitungan. Kontrol geometri/FPS divalidasi. Target 1–10 FPS mengikuti waktu kerja per frame serta governor audio.
- Build ESP-IDF v5.3.2 lulus. Uji host ESP32 8/8 lulus, termasuk classifier/tracker/fusion, API dengan autentikasi serta validasi atomik, dan perubahan pencahayaan gradual. Suite web 6/6 lulus. Uji aset lama diselaraskan dengan HTML dan bundle yang benar-benar disajikan.
- Belum ada port ESP32 untuk flash dan uji kamera. Hasil FPS live, stack high-water mark, dan dampak pada gap audio perlu diverifikasi di perangkat. Benchmark klasifikasi sintetis sebelumnya tetap 0,8437. Belum ada dasar untuk menyatakan target F1 lapangan 0,90 tercapai. Detail alokasi, metode, dan protokol ada di [Cv_esp32.md](Cv_esp32.md).
