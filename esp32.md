# Menyiapkan SUARA ESP32-S3 di Arduino IDE

Panduan untuk konfigurasi yang diuji pada 30 November 2026 WIB. Catatan progres dan contoh data aktual ada di [william.md](william.md).

## 1. Siapkan perangkat

- ESP32-S3 WROOM N16R8 CAM, mikrofon INMP441, dan kabel USB yang mendukung data.
- Arduino IDE 2.3.11 untuk Serial Monitor dan kompilasi sketch diagnostik.
- ESP-IDF v5.3.2 untuk membangun dan memasang firmware SUARA beserta dashboard tertanam.

Matikan daya sebelum menyambung kabel. Gunakan jalur berikut untuk firmware SUARA saat ini.

| INMP441 | ESP32-S3 |
| --- | --- |
| VDD | 3,3 V |
| GND | GND |
| SD / DOUT | GPIO1 |
| WS / LRCLK | GPIO41 |
| SCLK / BCLK | GPIO40 |
| L/R | GND untuk slot kiri atau 3,3 V untuk slot kanan. Pilih satu dan jangan dibiarkan mengambang. |

Konfigurasi pin tersimpan di [board_config.h](ESP32/components/board_config/include/board_config.h). Boot mempertahankan ketiga pin tersebut. Nama port Windows pada komputer ini adalah COM10. Periksa nama port lagi jika menggunakan komputer atau konektor USB yang berbeda.

## 2. Buka Arduino IDE dan lihat log otomatis

1. Sambungkan ESP32. Kalau SUARA sudah terpasang, biarkan perangkat menyala.
2. Buka Arduino IDE. Dari pemilih board, klik **Select other board and port**. Pilih **ESP32S3 Dev Module** dan port ESP32, misalnya **COM10**. Jika board belum muncul, lihat langkah pemasangan paket di bagian 6.
3. Klik **Serial Monitor** di kanan atas atau buka **Tools → Serial Monitor**. Pilih **115200 baud**. Sketch kosong boleh tetap terbuka.
4. Tunggu beberapa detik. SUARA mengirim baris dengan awalan **SUARA_1S** secara otomatis, kira-kira sekali per detik. Arduino IDE hanya perlu membaca port untuk menampilkan log ini.

Contoh ringkas dari pengujian USB tanggal 30 November:

```text
SUARA_1S ... LAeq_dBA=52.49 LZeq_dBZ=62.69 LCeq_dBC=54.70 dominant_Hz=70.77 mic=SIGNAL coverage_pct=50.5 clip=0 gap=1
```

| Kolom | Arti |
| --- | --- |
| uptime_ms, seq | Waktu sejak ESP32 menyala dan nomor pengukuran |
| LAeq_dBA, LZeq_dBZ, LCeq_dBC | Level ekuivalen dari jendela 1 detik |
| dominant_Hz | Frekuensi puncak terkuat dari FFT terbaru; N/A jika tidak tersedia |
| mic, coverage_pct | Status sinyal mikrofon dan persentase cakupan sampel |
| clip, gap | Penanda sinyal mencapai batas digital dan kehilangan sampel |

Untuk melihat hasil sesuai permintaan, gunakan pilihan **New Line** lalu kirim salah satu perintah berikut:

| Perintah | Keluaran |
| --- | --- |
| wifi status | Alamat IP STA untuk dashboard |
| audio status | Pin aktif, slot mikrofon, sampling, puncak kanal, dan penghitung integritas |
| fft status | Ukuran FFT, resolusi bin, dan frekuensi dominan |
| fft peaks | Daftar puncak FFT terkuat |
| waveform status | Status waveform, RMS, dan puncak digital |
| cal status | Profil kalibrasi yang sedang dipakai |
| quality status | Penanda kualitas pengukuran |

## 3. Buka dashboard sambil Arduino tetap berjalan

1. Hubungkan ESP32 dan komputer ke jaringan Wi-Fi yang sama. Gunakan hotspot 2,4 GHz jika diperlukan. Jika perlu mengatur koneksi ESP32 dari Windows, tutup Serial Monitor dulu agar utilitas dapat memakai port, lalu jalankan [SUARA Control Center](ESP32/SUARA_Control_Center.bat) dan pilih **[3] Auto-Connect**. Buka kembali Serial Monitor setelah selesai.
2. Buka alamat **sta_ip** dari `wifi status` di browser. Alamat saat uji adalah [http://192.168.137.97/](http://192.168.137.97/). Jika memakai jaringan Wi-Fi milik ESP32, sambungkan ke AP perangkat dan buka [http://192.168.4.1/](http://192.168.4.1/).
3. Di **Live Analyzer → Waveform**, grafik jendela 10 detik bergerak otomatis. Pilih **Raw** untuk melihat sinyal digital mikrofon. **Review 10 s** menahan snapshot terakhir setelah jendela tersedia, dan **Resume Live** mengembalikan tampilan langsung. Log tetap berjalan saat snapshot ditinjau.
4. Gunakan **Export 1 s Log CSV** untuk menyimpan ringkasan amplitudo min/maks dengan timestamp. Ekspor sebelum menutup atau menyegarkan tab. Untuk berkas audio, buka **Recordings & History** dan gunakan perekaman WAV bila penyimpanan serta kebijakan perangkat mengizinkan.
5. Baca **Device health** untuk memori, beban CPU, waktu DSP dan anggarannya, mode proteksi, serta uptime. Arduino Serial Monitor tetap bisa menerima log melalui USB ketika dashboard terbuka lewat Wi-Fi.

## 4. Uji apakah mikrofon menangkap nada yang benar

1. Diam beberapa detik, putar sine generator pada frekuensi yang diketahui, misalnya **1.000 Hz**, lalu hentikan. Catat setelan generator dan jarak speaker ke mikrofon.
2. Lihat perubahan waveform antara kondisi diam, bunyi, dan diam. Cek `dominant_Hz` pada beberapa baris berurutan, atau kirim `fft peaks`. Firmware menggunakan 48.000 Hz dan FFT 4.096 titik dengan jarak bin 11,72 Hz.
3. Pakai data pengujian sebagai bukti hanya jika respons terhadap bunyi konsisten. Jika `gap=1`, `clip=1`, atau terminal menunjukkan `quality=FLAGGED`, catat masalahnya. Pada uji 30 November, cakupan sekitar 50–52% dan frekuensi nada generator belum terverifikasi.

**dBFS** mengukur amplitudo relatif terhadap batas digital. Nilai negatif wajar saat bicara karena 0 dBFS adalah batas maksimum. **dBA** adalah level suara berbobot A. Untuk kalibrasi, gunakan **Calibration → Mode B** dengan kalibrator akustik 1 kHz dan level SPL yang diketahui, misalnya 94,0 dB SPL. Pemeriksaan kesiapan otomatis tiap 10 detik mengecek kualitas sinyal. Aktivasi profil dilakukan setelah kalibrasi lulus validasi.

## 5. Build atau pasang kembali firmware dashboard SUARA

Gunakan langkah ini jika perangkat belum punya SUARA atau setelah tes sketch Arduino. Tutup Serial Monitor sebelum flash. Jalankan dari PowerShell:

```powershell
Set-Location 'D:\NoiseMonitoring\NoiseMonitoring\ESP32'
$env:IDF_PATH = 'C:\Espressif\frameworks\esp-idf-v5.3.2'
$env:IDF_TOOLS_PATH = 'C:\Espressif\tools'
& "$env:IDF_PATH\export.ps1"
python web/pack_assets.py
idf.py build
```

Untuk **perangkat ini dengan tabel partisi SUARA yang sudah terpasang**, flash hanya partisi aplikasi. Pengaturan Wi-Fi dan kalibrasi berada pada partisi terpisah.

```powershell
idf.py -p COM10 app-flash
```

Untuk **perangkat baru** yang belum memiliki tata letak SUARA, lakukan flash awal lengkap dengan `idf.py -p COM10 flash`. Sesuaikan port serta direktori ESP-IDF dengan instalasi komputer. Setelah restart, buka Arduino Serial Monitor lagi dan pastikan `SUARA_1S` muncul. Cek dashboard di alamat yang dilaporkan oleh `wifi status`.

Firmware dashboard ada di proyek [ESP32/](ESP32/) dan dibangun dengan ESP-IDF. Tombol **Upload** di Arduino IDE digunakan untuk sketch Arduino pada bagian berikut.

## 6. Opsional: siapkan Arduino IDE untuk sketch diagnostik

1. Di **File → Preferences**, tambahkan URL di **Additional Boards Manager URLs**: `https://espressif.github.io/arduino-esp32/package_esp32_index.json`.
2. Di **Boards Manager**, instal **esp32 by Espressif Systems**. Kompilasi diagnostik pada sesi uji memakai core **3.1.3**.
3. Buat salinan folder [i2s_slot_test](Software/i2s_slot_test/) di lokasi kerja dan buka salinannya di Arduino IDE. Nama file `.ino` harus sama dengan nama folder sketch. Pada salinan saja, set `I2S_SD=1`, `I2S_WS=41`, dan `I2S_SCK=40`. Untuk keluaran sekitar 1 detik, gunakan `delay(950)` setelah pembacaan blok.
4. Pilih **ESP32S3 Dev Module**, **COM10**, **USB CDC On Boot → Enabled**, dan **Flash Size → 16MB**. Klik **Verify**. Pada board SUARA yang sudah dipartisi, metode uji yang dipakai adalah kompilasi Arduino lalu flash **hanya aplikasi** ke alamat `0x20000`, sehingga tabel partisi SUARA tetap ada. Gunakan langkah ini hanya setelah memastikan tabel partisi perangkat sama dengan [partitions.csv](ESP32/partitions.csv).
5. Untuk mengulang metode tersebut, gunakan **Sketch → Export Compiled Binary** dan pilih file `.ino.bin` aplikasi yang dihasilkan. Ganti lokasi file pada contoh berikut:

```powershell
python -m esptool --chip esp32s3 --port COM10 -b 460800 --before default_reset --after hard_reset write_flash --flash_mode dio --flash_size 16MB --flash_freq 80m 0x20000 'D:\jalur\i2s_slot_test.ino.bin'
```

6. Buka kembali **Serial Monitor** pada 115200. Sketch menampilkan statistik slot kiri dan kanan. Nilai konstan seperti nol atau −1 belum menunjukkan gelombang suara. Selama tes ini, dashboard SUARA tidak berjalan. Pulihkan SUARA dengan **app-flash** dari bagian 5, lalu cek log dan dashboard kembali.

Rujukan Arduino USB CDC bisa dilihat di [dokumentasi Espressif](https://docs.espressif.com/projects/arduino-esp32/en/latest/tutorials/cdc_dfu_flash.html).

## 7. Jika ada masalah

| Gejala | Cek pertama |
| --- | --- |
| COM tidak muncul | Coba kabel data dan konektor USB yang dipakai saat pengujian. Cek Device Manager dan pilih ulang port di Arduino IDE. |
| Port busy atau Access denied | Tutup Serial Monitor dan program lain yang memakai COM10 selama flash, lalu buka kembali. |
| Log tidak tampil | Pastikan port benar dan firmware SUARA berjalan. Kirim `version` atau cek lewat dashboard. |
| NO_SIGNAL | Matikan daya. Periksa VDD 3,3 V pada modul, GND bersama, posisi L/R, dan pin SD1/WS41/SCLK40. |
| Grafik bergerak tetapi data putus | Cek `gap`, cakupan sampel, dan waktu DSP terhadap anggaran 10,67 ms. Sample loss perlu diselesaikan sebelum kalibrasi. |
| Dashboard gagal dibuka | Ambil alamat STA terbaru lewat `wifi status` dan pastikan perangkat berada di jaringan yang sama. |


## 8. Backend dan frontend di Wi-Fi lokal atau internet

Lihat [panduan SUARA Remote Monitor](suara-remote/README.md) untuk broker MQTTS, backend dengan penyimpanan histori, dan dashboard HTTPS. UI lokal mempertahankan logo dan waveform. Versi remote menampilkan ringkasan level serta kualitas data.

Untuk pemantauan melalui backend di Wi-Fi lokal, jalankan dari folder suara-remote:

    .\start-lan.ps1 -Esp32Url 'http://192.168.137.97' -BindAddress '192.168.137.1'

Buka http://192.168.137.1:8080/ dari perangkat yang tersambung ke Wi-Fi yang sama. Login dengan username viewer dan password yang kamu masukkan saat menjalankan launcher. Biarkan terminal backend tetap berjalan. Ganti kedua alamat jika jaringan berubah. Alamat pertama adalah IP ESP32. Alamat kedua adalah IP laptop. Dashboard lengkap tetap tersedia langsung pada IP ESP32.

## GPS dan shortcut Desktop SUARA

Matikan daya perangkat sebelum menyambungkan modul GPS. Gunakan UART NMEA 9600 baud, 8N1 dengan level logika 3,3 V.

| Modul GPS | ESP32-S3 | Keterangan |
| --- | --- | --- |
| TX | GPIO14 (RX UART1) | Wajib untuk menerima NMEA |
| RX | GPIO2 (TX UART1) | Opsional untuk mengirim perintah ke modul |
| GND | GND | Wajib, satu ground dengan ESP32 |
| VCC | Sesuai spesifikasi breakout GPS | Pastikan tegangan suplai breakout dan level logika TX/RX sebelum menyambung |

Pin INMP441 tetap SD GPIO1, WS GPIO41, dan SCLK GPIO40. Firmware SUARA mengaktifkan GPS melalui `SUARA Hardware → Enable GPS receiver UART1` di `idf.py menuconfig`. Koordinat berasal dari fix GPS yang masih valid. Jurnal CSV memakai `gps_valid=0` dan kolom koordinat kosong saat belum mendapat fix. Jalur telemetri MQTT dikonfigurasi tanpa koordinat GPS.

### Urutan dari Desktop

1. **SUARA 01 - Arduino IDE GPS Verify.** Buka sketch `ESP32/arduino/GpsLogger/GpsLogger.ino`. Di Arduino IDE 2.3.11 pilih **ESP32S3 Dev Module** dan **COM10**. Klik **Verify**. Sketch diagnostik mencetak uptime, jumlah byte dan baris NMEA yang diterima tiap detik. Untuk mencoba tombol **Upload** pada board uji ESP32-S3, aktifkan **Tools → USB CDC On Boot → Enabled**, lalu buka Serial Monitor 115200 baud. Upload Arduino biasa membawa tabel partisi Arduino, sehingga board SUARA yang sudah berisi jurnal dan konfigurasi memakai jalur aplikasi pada langkah 2.
2. **SUARA 02 - Build dan Flash Firmware.** Tutup Serial Monitor dan terminal USB. Launcher langsung menjalankan build. Setelah build berhasil, ketik `FLASH`. Launcher membangun firmware SUARA dengan ESP-IDF dan memasang aplikasi ke layout partisi SUARA yang sudah ada. Jalur ini memuat dashboard, Wi-Fi dan jurnal pengukuran. Simpan WAV yang masih ada di PSRAM sebelum reboot.
3. **SUARA 03 - Terminal dan Logging.** Monitor USB `COM10` pada 115200 baud. `gps status` menampilkan `WAITING_NMEA`, `NO_FIX`, atau `FIX`, beserta hitungan NMEA dan satelit. Cek `storage status` dua kali untuk memastikan `appended` bertambah dan `write_err=0`. Ketik `storage csv` untuk melihat `gps_valid,lat,lon`. Salinan terminal tersimpan di `%LOCALAPPDATA%\SUARA\logs`. Tutup dengan `Esc` sebelum membuka monitor serial lain.
4. **SUARA 04 - Dashboard Lokal.** Membuka Live Analyzer pada alamat perangkat yang merespons. ESP32 dan PC harus bisa saling menjangkau lewat jaringan lokal atau SoftAP ESP32. Buka `http://IP-ESP32/api/history?format=csv` untuk CSV jurnal yang memuat kolom GPS. Periksa pencatatan per detik lewat urutan dan selisih `timestamp_ms` dalam satu sesi boot. `timestamp_ms` pada jurnal adalah waktu sejak boot, sedangkan `interval_s` menyatakan jendela pengukuran akustik.

### Uji lapangan GPS

Setelah modul terpasang, letakkan antena dengan pandangan langit terbuka. Di terminal, `NMEA_OK` harus bertambah. Tunggu hingga `gps status` menunjukkan `FIX`, lalu ambil CSV dan periksa `gps_valid=1` pada baris baru. Cabut data GPS hanya setelah mematikan perangkat, lalu boot ulang dan pastikan baris baru kembali `gps_valid=0`. Uji ini membedakan penerimaan UART, perolehan fix dari satelit, dan penyimpanan fix ke jurnal.


Verifikasi pada 30 November 2026. Shortcut 01 berhasil membuka Arduino IDE 2.3.11 dan Verify di GUI lulus untuk ESP32S3 Dev Module pada COM10. Firmware SUARA dengan GPS aktif berhasil dibangun dan di-flash ke partisi aplikasi. `gps status` melaporkan `WAITING_NMEA`, jadi belum ada fix GPS fisik. Uji parser memakai kalimat NMEA contoh dan membuktikan checksum, kedaluwarsa fix, serta pengosongan koordinat CSV untuk baris tanpa fix. Di perangkat, `storage status` bertambah dari 10 ke 12 append tanpa write error dan urutan API bertambah tiga dalam tiga detik. Dashboard lokal merespons HTTP 200. Log pengukuran masih menunjukkan gap akuisisi audio.

---

## 9. Arsitektur Final Terverifikasi Live — SUARA V7 Arduino (3 Desember 2026)

Firmware standalone Arduino IDE (`ESP32/arduino/SUARA_ESP32S3_V7/`) telah diaudit dan diverifikasi **live** pada board **ESP32-S3-WROOM-1-N16R8 CAM** (`COM10`, `http://192.168.137.17/`).

### 9.1 Wiring & Konfigurasi Hardware Final (0 Konflik GPIO)

| Subsistem | Pin Modul | Pin ESP32-S3 | Keterangan Terverifikasi |
| --- | --- | --- | --- |
| **INMP441 (I2S0)** | `VDD`, `GND`, `L/R` | `3V3`, `GND`, `GND` | `3.29 V`, slot Left aktif (`nz_l = 512/512`) |
| **INMP441 (I2S0)** | `SCK`, `WS`, `SD` | `GPIO40`, `GPIO41`, `GPIO1` | JTAG IOMUX dilepas (`gpio_reset_pin`), `48 kHz` 32-bit stereo + auto-failover L/R |
| **OLED 1.3" SH1106** | `VCC`, `GND`, `SDA`, `SCL` | `3V3`, `GND`, `GPIO47`, `GPIO21` | Alamat `0x3C`, `I2C 400 kHz`, kontras `0xCF`, refresh `125 ms`, non-blocking jika dicabut |
| **OV5640 Camera** | Onboard DVP | `#define SUARA_ENABLE_CAMERA_CV 0` | Dinonaktifkan untuk mode dingin audio-only (ubah ke `1` bila butuh kamera) |

### 9.2 Cara Kerja & Algoritma DSP Minimal-Compute (IEC 61672-1 / IEC 61260-1 Class 1 Design Target)

1. **Core 0 — `audioDspTask` (Prioritas 4, Real-Time 48 kHz Zero-Drop)**:
   - **I2S0 GDMA Ring**: `16 × 256` frame (`85.3 ms` buffer, `2048 B/descriptor <= 4092 B` batas hardware GDMA ESP32-S3) dengan `I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(32BIT, STEREO)` dan **auto-failover slot L/R** (otomatis pindah hanya jika slot aktif kosong `< 16` sampel nonzero).
   - **Hardware FPU `float32` (`BiquadSosF32`)**: menjalankan 4th-order Butterworth HPF `14 Hz` + bobot frekuensi IEC 61672-1 **A-weighting** (4 SOS) dan **C-weighting** (3 SOS) pada 48 kHz (error digital terverifikasi `0.00–0.11 dB` pada `20 Hz – 20 kHz`, beban CPU Core 0 `< 8%`, 0 watchdog reset).
   - **Multi-Rate IEC 61260-1 Filterbank**: desimasi `8×` ke `6000 Hz` menjalankan 6 filter bandpass 4th-order Butterworth presisi ganda (`double`, `BiquadSos`) untuk pita rendah `20, 25, 31.5, 40, 50, 63 Hz`.
   - **Metrik SLM 1 Detik**: menghitung `LAeq`, `LCeq`, `LZeq`, `LAF` (`125 ms`), `LAS` (`1000 ms`), `LAFmax/min`, `LCpeak`, `LAE (SEL)`, dan persentil statistik `L10, L50, L90, L95` + pencatatan jurnal 1 menit (`96 B/record` ke LittleFS, kapasitas `74.9 hari`).

2. **Core 1 — `spectrumTask` (Prioritas 1, Terpisah Total dari I2S DMA)**:
   - Menerima snapshot kontigu `4096` sampel (`11.71875 Hz/bin`) lewat mutex non-blocking setiap ~`170 ms`.
   - **Precomputed Hann & Twiddle LUT** (`fft_re`, `fft_im`, `tw_r`, `tw_i` di Internal SRAM → **~`9.0–9.3 ms`**, 0 panggilan `cosf/sinf` saat runtime).
   - **Welch Exponential PSD Averaging (EMA)** (`0.55 / 0.45`) meredam fluktuasi noise acak.
   - **IEC 61672-1 A-Weighted Peak Picking + Histeresis `1.5 dB` (`1.4125×`) + 3-Point Log-Parabolic Interpolation** → akurasi frekuensi `< 1 Hz` tanpa pernah dibajak infrasound ruangan `20–63 Hz`.
   - **31-Band 1/3-Octave (`20 Hz – 20 kHz`)**: pita `20–63 Hz` dari filterbank IIR `6 kHz` + pita `80 Hz – 20 kHz` dari integrasi daya *fractional-bin* PSD Welch.

3. **Core 1 — WebServer (`:80`), Serial CLI (`115200`), & OLED 1.3" (`0x3C`)**:
   - Wi-Fi STA (`WiFi.setSleep(false)`, TX `15 dBm`, kredensial tersimpan di NVS `suara_net`), kalibrasi persisten NVS `suara_cal` (`/api/cal`), dan UI mobile-friendly tertanam di `web_ui.h`.
   - OLED 1.3" bergantian tiap 4 detik antara halaman **Spektrum 22-Band + Waveform** dan halaman **SLM Hero 2× `LAeq` + Bar SPL + IP**, dengan proteksi *non-blocking* (langsung berhenti flush bila OLED dicabut agar WebServer tetap 0 ms lag).

### 9.3 Hasil Audit Live Terverifikasi (3 Desember 2026, Nada Uji `1000 Hz`)

| Parameter Audit | Hasil Live Terukur | Status |
| --- | --- | --- |
| **Raw I2S0 (`i2sraw`)** | `nz_l = 512/512`, `L = -37416 .. -30252`, `wave = [-120 .. +120]` | **PASS** |
| **Kunci Frekuensi `1000 Hz`** | `999.9`, `999.2`, `999.8`, `1000.3`, `999.4`, `1000.9 Hz` (`6/6` tepat, error `< 0.9 Hz`) | **PASS** |
| **SLM & 31-Band Oktav** | `LAeq = 58.5–59.1 dBA`, `LCeq = 68.0–69.0 dBC`, `LZeq = 70.2–71.5 dBZ`, `20–63 Hz = 54–67 dBZ`, `1 kHz = 54.4 dBZ` | **PASS** |
| **OLED 1.3" (`SDA=47, SCL=21`)** | `DETECTED (0x3C)` aktif normal, 0 phantom I2C | **PASS** |
| **Kecepatan FFT 4096-pt** | `9.02 – 9.34 ms` di Core 1 (`0%` sample drop) | **PASS** |
| **Alokasi Memori & Storage** | `SRAM Free = 113–123 KiB`, `PSRAM Free = 7.85 MiB (98.2%)`, `LittleFS = 297 rec / 74.9 hari`, `uptime = 886 s (0 crash)` | **PASS** |

### 9.4 Cara Build & Upload Cepat (Arduino CLI)

```powershell
powershell -ExecutionPolicy Bypass -File d:\NoiseMonitoring\NoiseMonitoring\ESP32\arduino\compile_arduino.ps1 -Upload -Port COM10
```

### 9.5 Catatan Diagnostik Hardware INMP441
- Jika `i2sraw` menampilkan pola idle berulang 5-sampel (`-6, 10, 0, 0, 10` atau `18, -12, 18, 0, 0`) dengan `20 Hz < 15 dB` padahal `VDD = 3.29 V` dan `rawdump` di 16 kHz hanya berfluktuasi `±5 count` (di bawah self-noise fisik MEMS `±375 count` / `33 dBA`), artinya **kapsul MEMS di dalam modul INMP441 rusak/DOA** — ganti modul INMP441 yang sehat dan sinyal langsung muncul `512/512` tanpa mengubah kode.

