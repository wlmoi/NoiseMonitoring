# SUARA — Dokumentasi Antarmuka Web, Alokasi Tipe Data, dan OLED Live

Dokumentasi teknis untuk antarmuka web **SUARA** (berbasis desain editorial instrumen kertas arsip hangat `#f4f2ed`, tinta gelap `#101113`, aksen amber `#dd5a1e`, teal `#0e7a6b`, dan viewport grafik gelap `#14161a`), ekspor CSV UTF 8, alokasi tipe data perangkat keras ESP32 S3, serta tampilan langsung OLED 1.3 inci.

---

## 1. Navigasi Menu dan Antarmuka Mobile Friendly

Antarmuka web dilengkapi **tombol menu 3 garis (Hamburger Drawer)** di pojok kanan atas, **navigasi bar atas** untuk layar desktop (`>= 860px`), dan **Bottom Navigation Bar** untuk layar ponsel (`< 860px`). Seluruh teks antarmuka bersih tanpa karakter pemisah berlebihan dan dilengkapi ikon SVG inline tanpa ketergantungan internet.

| Urutan | Menu | Fungsi Utama |
|---|---|---|
| `01` | **SLM** | Meter real time `LAeq` 1 detik dan sesi, `LCeq`, `LZeq`, `LAE SEL`, `LAF 125ms`, `LAS 1000ms`, `LAF Max`, `LAS Max`, `LCpeak`, `LApeak`, 3 puncak frekuensi dominan, statistik `L10 L50 L90 L95`, grafik riwayat waktu 60 detik, gelombang suara 48 kHz, dan tombol reset sesi. |
| `02` | **FFT OCT** | Analisis frekuensi 20 Hz hingga 20 kHz dengan 4 mode tampilan (Gabungan, FFT 4096 titik logaritmik, 31 pita sepertiga oktaf IEC 61260, Gelombang penuh), fitur Tahan Puncak (Peak Hold), Bekukan (Freeze), dan Simpan PNG. |
| `03` | **COMVIS** | Kontrol kamera OV5640 (Mode Tidur Kamera, Balik Vertikal, Cermin Horizontal, Ambil Foto), pratinjau langsung saat `SUARA_ENABLE_CAMERA_CV` aktif, penghitung 4 kelas kendaraan (Sepeda Motor, Mobil, Truk Sedang, Kendaraan Berat), dan estimasi rekonstruksi LAeq saat sumber dibisukan. |
| `04` | **DATA** | Pratinjau tabel CSV rekaman 1 menitan langsung dari LittleFS, tombol **Unduh CSV 31 Hari** (`/api/history.csv`), **Unduh CSV Sesi 1 Detik**, **Salin CSV**, **Kalibrator Akustik NVS Persisten** (94.0 dB, 114.0 dB, manual offset dB, reset 0 dB), metrik kapasitas memori Flash SRAM PSRAM, status OLED, dan telemetri JSON mentah. |
| `05` | **ABOUT** | Penjelasan cara kerja sistem end to end, tabel rinci **Alokasi Tipe Data dan Memori ESP32 S3**, standar acuan (IEC 61672, IEC 61260, WHO 2018, Kepmen LH 48 Tahun 1996), dan bagian **Creators**. |

---

## 2. Auto Refresh dan Auto Reload

1. **Header Tanpa Cache**: Halaman `/` dan API `/api/live`, `/api/status`, `/api/history.csv` menggunakan `Cache-Control: no-store` dengan `charset=utf-8`.
2. **Polling Real Time 350 ms**: `/api/live` memperbarui seluruh angka meter, grafik waktu, spektrum FFT, 31 pita oktaf, dan gelombang secara otomatis.
3. **Auto Reload Pembaruan Firmware**: `/api/status` mengirimkan stempel `build_id`. Begitu firmware baru diunggah ke ESP32 S3, tab browser yang sedang terbuka otomatis menjalankan `location.reload()`.
4. **Sinkronisasi Tab Aktif**: Event `visibilitychange` langsung memperbarui data begitu pengguna kembali membuka tab di desktop atau HP.

---

## 3. Alokasi Tipe Data dan Memori ESP32 S3 (Kenapa Sistem Bekerja Stabil)

ESP32 S3 (Xtensa LX7 dual core 240 MHz) memiliki **FPU perangkat keras khusus FP32 (`float` 32 bit)**, Internal SRAM 512 KiB, Octal PSRAM 8 MiB, dan SPI Flash 16 MiB.

| Subsistem | Tipe Data | Lokasi Memori | Alasan Teknis |
|---|---|---|---|
| **Input I2S INMP441** | `int32_t` (24 bit signed) | Internal DRAM GDMA (`16 x 256` frame = `85.3 ms`) | Ukuran 2048 byte per deskriptor berada di bawah batas keras GDMA ESP32 S3 (4092 byte) sehingga akuisisi 48 kHz berjalan tanpa satu pun sampel hilang. |
| **Filter Bobot 48 kHz (HPF 14 Hz, A, C, Fast, Slow)** | **`FP32` (`float` 32 bit IEEE 754)** | Register FPU Core 0 | Dieksekusi langsung oleh FPU perangkat keras dalam 1 siklus FMA (15 kali lebih cepat dibanding emulasi software `FP64`), menurunkan beban CPU 0 di bawah 8 persen dengan galat digital terverifikasi `0.00` hingga `0.11 dB` (target desain IEC 61672 Kelas 1). |
| **Filterbank 20 hingga 63 Hz & Akumulator Sesi** | **`FP64` (`double` 64 bit)** | Internal SRAM | Berjalan ringan pada laju `6 kHz` (hasil desimasi 8 kali). Presisi mantissa 53 bit menjaga kestabilan kutub IIR dekat lingkaran satuan (`0.996`) dan mencegah galat akumulasi energi jangka panjang. |
| **Buffer Kerja FFT 4096 & Twiddle LUT** | **`FP32` (`float` 32 bit)** | Internal SRAM (`48 KiB`) | `fft_re[4096]`, `fft_im[4096]`, `tw_r[2048]`, `tw_i[2048]` ditaruh di SRAM cepat sehingga FFT 4096 selesai dalam ~9.2 ms pada Core 1 tanpa memanggil `cosf` atau `sinf`. |
| **Hann LUT, Welch PSD EMA, Bobot A, Snapshot** | **`FP32` (`float` 32 bit)** | Octal PSRAM 8 MiB (`MALLOC_CAP_SPIRAM`) | Menghemat Internal SRAM agar tumpukan Wi Fi dan WebServer selalu memiliki ruang bebas di atas 120 KiB. |
| **Gelombang & Framebuffer OLED** | `int8_t` & `uint8_t` | Internal SRAM (`1 KiB`) | 64 titik gelombang (`-120` hingga `+120`) dan framebuffer OLED 128x64 (`1024 byte`). |
| **Rekaman Lokal 31 Hari (LittleFS)** | Struct biner packed **`MeasurementRecord96` (`96 byte`)** + `uint32_t` CRC32 + `uint64_t` seq | SPI Flash (`9.9 MiB`) | Kapasitas retensi terverifikasi **74.9 hari** pada interval 1 menit tanpa koneksi internet. |
| **Web HTML, REST JSON, dan File CSV** | **`UTF-8`** teks murni | Flash PROGMEM & HTTP | Standar RFC 4180 CSV (`text/csv; charset=utf-8`) dan JSON (`application/json; charset=utf-8`), kompatibel langsung dengan Excel, Python Pandas, dan R. |
| **Kalibrasi & Wi Fi** | `FP32` `offset_db`, `bool` `user_cal`, `UTF-8` SSID | Partisi NVS Flash | Tersimpan permanen melewati siklus mati daya dan unggah ulang firmware. |

---

## 4. Tampilan Live OLED 1.3 Inci (`0x3C`, `SDA=GPIO47`, `SCL=GPIO21`)

Layar OLED memperbarui tampilan pada 8 Hz dan bergantian setiap 4 detik antara 2 halaman beresolusi tinggi:
1. **Halaman 1 — SLM Hero Digit Besar (2x Scale `10x14 px`)**:
   - Baris atas: `SUARA SLM` dan frekuensi dominan (`Hz` atau `kHz`).
   - Tengah atas: Angka **`LAeq` ukuran besar 2x** (`DBA LAEQ`) yang mudah dibaca dari jauh.
   - Tengah: **SPL Bar Meter horizontal** (20 hingga 110 dBA).
   - Bawah: `LCeq`, `LZeq`, `L90`, `L10`, `L50`, dan **alamat IP Wi Fi aktif**.
2. **Halaman 2 — Spektrum dan Gelombang Live**:
   - Header: `LAeq` dan frekuensi dominan.
   - Tengah: Grafik batang **22 pita sepertiga oktaf**.
   - Bawah: **Osiloskop gelombang suara 64 titik** real time.

---

## 5. Creators

- **01 William Anthony** — [LinkedIn](https://www.linkedin.com/in/wlmoi/) | [Portofolio](https://wlmoi.vercel.app)
- **02 Johanna Sekar Mumpuni** — [LinkedIn](https://www.linkedin.com/in/johanna-sekar-mumpuni-521a7a279/)
- **03 Muhammad Ridwan Adrian** — [LinkedIn](https://www.linkedin.com/in/muhammad-ridwan-adrian-3b88493a8/)

---

## 6. Berkas Sumber Utama

- Antarmuka Web Editorial: [web_ui.h](file:///d:/NoiseMonitoring/NoiseMonitoring/ESP32/arduino/SUARA_ESP32S3_V7/web_ui.h)
- Firmware Utama & REST Server: [SUARA_ESP32S3_V7.ino](file:///d:/NoiseMonitoring/NoiseMonitoring/ESP32/arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino)
- Mesin DSP Kelas 1 & FFT LUT: [acoustic_dsp.h](file:///d:/NoiseMonitoring/NoiseMonitoring/ESP32/arduino/SUARA_ESP32S3_V7/acoustic_dsp.h)
- Driver OLED 1.3 Inci Digit Besar: [oled_display.h](file:///d:/NoiseMonitoring/NoiseMonitoring/ESP32/arduino/SUARA_ESP32S3_V7/oled_display.h)
- Penyimpanan 31 Hari LittleFS & CSV: [storage_31d.h](file:///d:/NoiseMonitoring/NoiseMonitoring/ESP32/arduino/SUARA_ESP32S3_V7/storage_31d.h)
