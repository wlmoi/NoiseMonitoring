# SONOMETRI B200 (Release Kurasi Final)

Folder ini berisi **hanya** paket rilis final SONOMETRI ESP32-S3 N16R8 yang sudah terverifikasi live pada perangkat keras (`COM11`) dan cloud produksi `https://sonometri.vercel.app`. Build lama telah dipindahkan ke `_archive_legacy_builds/`.

## Isi Folder
- `PANDUAN_LENGKAP_SONOMETRI_B200.pdf` : Dokumentasi teknis lengkap (SSH & validasi, DSP, memori, estimasi suhu 1,5x, ON/OFF TinyML, wiring INMP441/u-blox/INA219/OLED, dan panduan program end-to-end).
- `SONOMETRI_FINAL/` : Folder sketch Arduino siap buka & flash langsung (berisi `SONOMETRI_FINAL.ino` + seluruh 13 file `.h` yang dibutuhkan).

## Cara Cepat Memprogram (End-to-End)
1. Buka `SONOMETRI_FINAL/SONOMETRI_FINAL.ino` di **Arduino IDE 2.x** (pastikan board package `esp32 by Espressif Systems` v3.x terpasang).
2. Atur **Tools** untuk **ESP32S3 Dev Module**:
   - `USB CDC On Boot`: Default (atau Disabled jika memakai port UART CH343 `COM11`)
   - `Flash Mode`: `QIO 80MHz`
   - `Flash Size`: `16MB (128Mb)`
   - `Partition Scheme`: `16M Flash (3MB APP/9.9MB FATFS)`
   - `PSRAM`: `OPI PSRAM`
   - `CPU Frequency`: `240MHz (WiFi)`
3. Pilih port COM ESP32-S3 (misal `COM11`), lalu klik **Upload**.
4. Atau via CLI 1 baris:
   ```powershell
   arduino-cli compile --fqbn "esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=default,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CPUFreq=240" "SONOMETRI_FINAL"
   arduino-cli upload -p COM11 --fqbn "esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=default,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CPUFreq=240" "SONOMETRI_FINAL"
   ```

## Ringkasan Konfigurasi Default
- **DSP**: 48 kHz, 1 jalur HPF Orde 5 (`14 Hz`, ON), 31 pita 1/3 oktaf Orde 6 IEC 61260-1 Kelas 1, Kalibrasi `Layer1po = -26,00 dB` + `Layer2` per pita, jendela live `96.000` sampel (2 detik), snapshot OLED 10 detik (`:00..:50`), rekap 60 detik batas UTC `:00Z`.
- **Cloud & Offline**: Opsi A hemat Neon (`< 100 MB/bulan`), kirim rekap 60 detik saja, antrean offline persisten Flash LittleFS 180 menit (`/sonometri_cloud_pending.jsonl`), anti-duplikat DB `ON CONFLICT DO NOTHING`.
- **TinyML**: **Default OFF** (`OLED detik 40..59` menampilkan `REKAP 60S & STATUS NODE`). Ubah ON/OFF kapan saja via tombol fisik `BOOT (GPIO0)`, tombol Web UI (`/` atau `/sonometri`), `/api/tinyml?toggle=1`, atau Serial CLI `tinyml on` / `tinyml off`.
- **Pin Bebas Konflik (Plug-and-Play)**: INMP441 (`SCK=40, WS=41, SD=1+100k`), OLED + Sensor Daya INA219 (`SDA=47, SCL=21`, auto-deteksi & estimasi % baterai Li-Ion 1S/2S), GPS u-blox (`RX=14, TX=2`, parser NMEA `$GxGGA/$GxRMC` UART1 9600 baud bawaan).
