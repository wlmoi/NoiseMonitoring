# SONOMETRI — Peta Audit Baseline (`ESP32/`)

> **Tanggal Audit**: 10 Desember 2026  
> **Sumber Baseline (Hanya Baca / Read-Only)**: `D:\NoiseMonitoring\NoiseMonitoring\ESP32`  
> **Folder Hasil Baru (Varian SONOMETRI)**: `D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI`  
> **Prinsip**: Tidak ada satu pun file di `ESP32/` yang diubah; cache, rahasia, kredensial Wi-Fi, dan data uji pribadi tidak disalin ke varian SONOMETRI.

---

## 1. Lingkungan Build Baseline Terverifikasi

| Parameter | Nilai Terverifikasi | Sumber Bukti |
| :--- | :--- | :--- |
| **Target Board** | ESP32-S3-WROOM-1-N16R8 CAM (SKU ESP-0100) | `ESP32/pinplanning.md`, `ESP32/arduino/SUARA_ESP32S3_V7/pin_config.h` |
| **FQBN Aktif** | `esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CPUFreq=240` | `ESP32/arduino/SUARA_ESP32S3_V7/build/esp32.esp32.esp32s3/build.options.json`, `ESP32/arduino/compile_arduino.ps1` |
| **Arduino ESP32 Core** | `3.3.12` (`arduino-cli.exe` bundled di `D:\NoiseMonitoring\arduino-ide_2.3.11_Windows_64bit`) | `build.options.json` |
| **Flash / PSRAM / CPU** | `16 MiB` QIO Flash / `8 MiB` Octal (OPI) PSRAM / `240 MHz` Dual-Core Xtensa LX7 | `build.options.json`, `partitions.csv` |
| **Mode USB** | `USBMode=hwcdc, CDCOnBoot=cdc` (Native USB-Serial/JTAG pada GPIO19/20) | `build.options.json` |
| **Partisi Arduino Aktual** (`app3M_fat9M_16MB`) | `nvs` `20 KiB` (`0x9000`), `otadata` `8 KiB`, `app0` `3 MiB` (`0x300000`), `app1` `3 MiB` (`0x300000`), `ffat` `9.875 MiB` (`0x9E0000` = `10.354.688 B`), `coredump` `64 KiB` | `ESP32/arduino/SUARA_ESP32S3_V7/build/esp32.esp32.esp32s3/partitions.csv` |
| **Partisi ESP-IDF (Cabang Terpisah)** | `nvs` `24 KiB`, `cal_nvs` `56 KiB`, `ota_0` `4 MiB`, `ota_1` `4 MiB`, `storage` `7 MiB`, `models` `896 KiB` | `ESP32/partitions.csv` *(TIDAK dicampur ke build Arduino)* |
| **Library Eksternal Arduino** | 0 library pihak ketiga (hanya core ESP32 `WiFi`, `WebServer`, `LittleFS`, `Preferences`, `Wire`, `esp_camera`, `driver/i2s_std.h`, `SD_MMC` untuk varian SD) | `SUARA_ESP32S3_V7.ino` |
| **Kompilasi Baseline Terpisah** | Dijalankan ke `SONOMETRI/build_baseline_verify/` tanpa menyentuh `ESP32/` | Lihat `SONOMETRI/evidence/baseline_compile_report.txt` |

---

## 2. Inventarisasi Menyeluruh `ESP32/` & Keputusan Varian

| Lokasi (`ESP32/...`) | Fungsi | Versi / Cabang | Status Aktif di Baseline | Bukti | Keputusan untuk `SONOMETRI` |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino` | Firmware utama Arduino: I2S0 48 kHz stereo auto-L/R, Core 0 DSP, Core 1 FFT, OV5640 opsional (`SUARA_ENABLE_CAMERA_CV=0` default dingin, dapat diaktifkan), OLED, LittleFS, WebServer, Wi-Fi/Cloud | V7 Arduino (build `Dec 9 2026`) | **AKTIF (Teruji fisik di board)** | Build & flash verified di `COM10` | **DIADAPTASI** ke `SONOMETRI/firmware/SONOMETRI_V1/SONOMETRI_V1.ino` (diubah ke blok `125 ms` → rekaman `10 s`, kamera & OLED tetap, jalur SD opsional, tanpa kewajiban cloud/server) |
| `arduino/SUARA_ESP32S3_V7/acoustic_dsp.h` | DSP IEC 61672-1: unpack `>> 8`, norm `/2^23`, DC EMA `0.0005`, HPF14 orde-4 SOS, `K_cal` (`-26 dBFS @ 94 dB` + offset NVS), A-weighting 4-SOS FP32, C-weighting 3-SOS, Z-weighting, Fast/Slow, 4096-pt FFT + Hann/Twiddle LUT + 31-band oktaf | V7 Arduino | **AKTIF** | Galat digital A `0,0064 dB` | **DIADAPTASI** ke `sonometri_dsp.h` — pertahankan jalur unpack/DC/HPF14/`K_cal`/A/Z; ubah agregasi menjadi blok `125 ms` (`6.000` sampel) → `80` blok (`480.000` sampel) = `10 s`, dominan Hz dari agregasi energi spektrum 10 s dengan `peak quality` (`UNKNOWN` bila datar/noise); **tanpa log array 1/3-oktaf** |
| `arduino/SUARA_ESP32S3_V7/pin_config.h` | Peta pin ESP-0100 + `static_assert` 0 konflik (`SCK=40, WS=41, SD=1`, OV5640, Aux I2C `47/21`, GPS `14/2`, `SD_D0=-1`) | V7 Arduino | **AKTIF** | Kompilasi `static_assert` lulus | **DIADAPTASI** ke `sonometri_pins.h` — tambah dukungan profil dual: `NO_SD` (`SCK=40`) & `WITH_SD` (`SCK=42` provisional, `SD_CLK=39, CMD=38, D0=40`), cek konflik kompilasi |
| `arduino/SUARA_ESP32S3_V7/storage_31d.h` | Ring-buffer LittleFS 96 B/record @ 60 s (`seq`, `epoch_s`, `laeq`, `lceq`, `lzeq`, `laf_max`, `dom_hz`, CRC32) | V7 Arduino | **AKTIF** | Teruji 2.469 record di flash | **DIGANTI (Varian 10 s)** menjadi `sonometri_storage.h` — format biner chunked eksplisit (`14 B`/payload + header sesi/chunk + CRC32) untuk **535.680 rekaman (62 hari @ 10 s)** pada LittleFS + antrean salin asinkron deduplicated ke microSD FAT32; **tanpa ringkasan 60 s** |
| `arduino/SUARA_ESP32S3_V7/oled_display.h` | Driver OLED 1.3" SH1106/SSD1306 tanpa dependensi (128×64, I2C `0x3C/0x3D`, 8 FPS) | V7 Arduino | **AKTIF** | Terverifikasi fisik (`oled_ok=true`) | **DIPAKAI / DIADAPTASI** ke `sonometri_oled.h` — tampilkan `LAeq,10s`, `LZeq,10s`, dominan Hz (atau `---` saat `UNKNOWN`), status storage (`OK/PEND/ERR/OVF`), tanpa log oktaf |
| `arduino/SUARA_ESP32S3_V7/web_ui.h` | Dashboard web lokal tertanam di Flash (SLM, FFT/Spektrum langsung, Kamera OV5640, Data CSV, Kalibrasi NVS) | V7 Arduino | **AKTIF** | HTTP 200 di IP lokal | **DIADAPTASI** ke `sonometri_web_ui.h` — fokus lokal mandiri tanpa server pusat: status storage (sehat/tertunda/gagal/overflow), ekspor CSV 10 s & trace diagnostik 125 ms ke HP/laptop, kontrol kamera, kalibrasi, profil mic (`MIC-0M/1M/10M`) |
| `arduino/SUARA_ESP32S3_V7/avnet_v7.h` | Stub/kerangka audio-visual TinyML 4 kelas kendaraan | V7 Arduino | Opsional (`tflite_loaded=false`) | Tidak aktif saat `SUARA_ENABLE_CAMERA_CV=0` | **DIJADIKAN REFERENSI** (tidak dimasukkan jalur wajib pengukuran kebisingan; kamera OV5640 tetap didukung murni untuk dokumentasi/preview) |
| `arduino/compile_arduino.ps1` | Skrip kompilasi/upload `arduino-cli` dengan FQBN baku | V7 Arduino | **AKTIF** | Kompilasi 0 galat | **DIADAPTASI** ke `SONOMETRI/tools/build_sonometri.ps1` (build terpisah ke `SONOMETRI/build/`, tanpa auto-upload) |
| `arduino/GpsLogger/GpsLogger.ino` | Skrip uji GPS UART1 minimal | Utilitas | Tidak aktif | Hanya tes terpisah | **DIJADIKAN REFERENSI** (pola UART1 GNSS opsional `RX=14, TX=2`) |
| `pinplanning.md` & `docs/PIN_PLANNING.md` | Panduan pin ESP-0100, memori 16M/8M OPI, catatan konflik `GPIO40` SD vs I2S SCK | V7 | **AKTIF (Rujukan Utama)** | Sinkron dengan `pin_config.h` | **DIJADIKAN REFERENSI** utama + diperluas di `SONOMETRI/HARDWARE_AND_MIC_MODES.md` |
| `components/board_config/include/board_config.h` | Peta pin cabang ESP-IDF (`ESP-0100 PROVISIONAL`) | ESP-IDF v5.3.2 | Cabang ESP-IDF (tidak dicampur Arduino) | Sinkron `SCK=40, WS=41, SD=1` | **DIJADIKAN REFERENSI** (verifikasi paritas pin) |
| `docs/HARDWARE_BRINGUP.md` | Prosedur bring-up fisik & uji kontinuitas | Pre-V7 / ESP-IDF | **KONFLIK PIN DITEMUKAN!** | Baris 13–15 menulis `SCK=41, WS=1, SD=42` — **bertentangan** dengan `pin_config.h` (`SCK=40, WS=41, SD=1`) | **DISELARASKAN** di `SONOMETRI/HARDWARE_AND_MIC_MODES.md` & `ASSUMPTIONS.md` (dokumen `ESP32/` asli tidak diubah) |
| `docs/POWER_BUDGET.md` | Estimasi arus/daya subsistem ESP32-S3 + Wi-Fi + OV5640 + SD + LDO | V7 | Referensi desain | Estimasi datasheet (belum uji ammeter unit) | **DIJADIKAN REFERENSI** untuk perhitungan catu daya & brownout di `HARDWARE_AND_MIC_MODES.md` |
| `components/*`, `main/*`, `CMakeLists.txt`, `sdkconfig*`, `partitions.csv` | Cabang ESP-IDF v5.3.2 (35 komponen modular) | ESP-IDF v5.3.2 | Cabang terpisah | Build ESP-IDF terpisah dari Arduino V7 | **DIJADIKAN REFERENSI** (koefisien filter, audit standar, protokol; **TIDAK dicampur** ke build Arduino SONOMETRI) |
| `calibration_profiles/*.json` & `measurement_protocols/*.md` | Profil kalibrasi Mode A/B/C & SOP bench/field | V7 | Referensi protokol | Mode A nominal `-26 dBFS`, Mode B kalibrator `94 dB` | **DIJADIKAN REFERENSI** untuk `DSP_MATEMATIS.md` & `STANDARDS_MATRIX.md` |
| `standards/*.md`, `REFERENCES.md`, `requirements/*` | Review IEC 61672, IEC 61260, regulasi & batas klaim | V7 | Referensi standar | Menegaskan `STANDARD_TEXT_REQUIRED` | **DIJADIKAN REFERENSI** untuk `SONOMETRI/STANDARDS_MATRIX.md` |
| `reports/SUARA_V7_AUDIT_REPORT.md` & `evidence/legacy_compatibility_audit.json` | Laporan audit multidisiplin & perbandingan kode lama | V7 | Bukti historis | Error digital A `0,0064 dB` | **DIJADIKAN REFERENSI** |
| `hardware_cad/*` | Casing 3D cetak V1/V2 & `Mic_atas.stl` | V7 | Referensi CAD | Model OBJ/STL | **DIJADIKAN REFERENSI** (di `SONOMETRI/cad/` diutamakan box bergasket + dudukan cetak) |
| `web/*` | Dashboard Cloud Vercel + Neon PostgreSQL 16 + SQLite lokal | V7 Cloud | Aktif terpisah | Memerlukan server/cloud | **DIJADIKAN REFERENSI OPSIONAL** (server pusat **bukan** prasyarat pengukuran/riwayat lokal SONOMETRI) |
| `ESP32 testing/*` | Data uji lapangan & audit 9 Des 2026 | Data pribadi | Hanya arsip | Bukti jeda cloud & perilaku LittleFS | **TIDAK DISALIN** (hanya dikutip seperlunya sebagai bukti teknis jeda jaringan & kebutuhan `dom_hz` lokal) |

---

## 3. Ringkasan Perubahan Varian yang Disengaja (V7 → SONOMETRI)

| Aspek | Baseline V7 (`ESP32/`) | Varian SONOMETRI (`SONOMETRI/`) | Alasan & Dampak |
| :--- | :--- | :--- | :--- |
| **Interval Reguler** | 60 detik (`44.640`–`89.280` rec) | **10 detik** (`80` blok × `125 ms` = `480.000` sampel @ `48 kHz`) | Resolusi waktu 6× lebih rapat; **tidak** menulis ringkasan 60 s (gap B200 dicatat untuk keputusan TA) |
| **Target Retensi 62 Hari** | 89.280 rec × 96 B = `8,17 MiB` | **535.680 rec** × `14 B` (+ header/CRC chunk `~14,73 B/rec`) = **`7,53 MiB`** | Tetap muat di LittleFS `9,875 MiB` tanpa ubah partisi, plus salinan asinkron opsional ke microSD 32 GB FAT32 |
| **Frekuensi Dominan** | Rata-rata/puncak `dom_hz` per detik 60 s | Puncak energi spektrum **teragregasi selama 10 detik** dengan uji *peak quality* (`UNKNOWN` jika datar/noise; **tidak pernah `0 Hz`**) | Menghindari bias rata-rata angka Hz dan mencegah klaim nada palsu pada noise broadband |
| **Jalur Storage SD** | Nonaktif (`kSdD0Pin = -1`, konflik `GPIO40`) | Varian `SONOMETRI_ENABLE_SDMMC=1` memindah **hanya `SCK` → `GPIO42`** (provisional), `WS=41`, `DOUT=1`, `SD_CLK=39, CMD=38, D0=40` | Memungkinkan LittleFS + microSD simultan tanpa menyentuh kamera OV5640 |
| **Trace 125 ms** | Tidak ada | **Ring RAM diagnostik terbatas** (240 blok = 30 s, ekspor HTTP/SD berbatas durasi, bukan histori 62 hari) | Diagnostik gap/clipping/level blok 125 ms tanpa raw PCM atau log 1/3-oktaf |
| **Ketergantungan Server** | Cloud push aktif ke Vercel/Neon | **0 ketergantungan server/SBC** — seluruh ukur, riwayat 62 hari, dan ekspor CSV berjalan mandiri di ESP32-S3 + HP/laptop | Menjamin akuisisi tetap jalan penuh saat offline |
