# SONOMETRI — Catatan Bukti, Asumsi, dan Blocker (`ASSUMPTIONS.md`)

> **Urutan Bukti Wajib**: (1) Kode & konfigurasi V7 aktif → (2) Artefak & bukti uji V7 → (3) Skema/datasheet PCB & IC → (4) Dokumen TA → (5) Asumsi kerja eksplisit.  
> **Prinsip Fisik**: Kode membuktikan *konfigurasi firmware*, bukan koneksi solder atau kontinuitas PCB aktual.

---

## 1. FAKTA (Terverifikasi dari Kode, Konfigurasi, Log, atau Datasheet)

| ID | Fakta | Bukti Sumber |
| :--- | :--- | :--- |
| **F-01** | Target MCU adalah **ESP32-S3-WROOM-1-N16R8 CAM (SKU ESP-0100)** dengan 16 MiB QIO Flash (`GPIO26–32`), 8 MiB Octal PSRAM (`GPIO33–37`), 512 KiB SRAM, dual-core 240 MHz. | `ESP32/pinplanning.md`, `build.options.json`, hasil `esptool` & `status` V7 (`MAC 28:84:85:8c:02:f0`) |
| **F-02** | Core Arduino ESP32 terpasang adalah **`3.3.12`** dengan FQBN `esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CPUFreq=240`. | `ESP32/arduino/SUARA_ESP32S3_V7/build/esp32.esp32.esp32s3/build.options.json` |
| **F-03** | Partisi `ffat` pada skema `app3M_fat9M_16MB` berukuran tepat `0x9E0000` = **`10.354.688 B` (`9,875 MiB`)** dan di-mount dengan LittleFS (`LittleFS.begin(..., "ffat")`). | `partitions.csv`, `ESP32/arduino/SUARA_ESP32S3_V7/storage_31d.h` L78–79, `/api/status` V7 (`total_bytes=10354688`) |
| **F-04** | Firmware V7 memakai `I2S_NUM_0` stereo 32-bit Philips @ `48.000 Hz`, 16 deskriptor × 256 frame (`85,3 ms`), unpack `s24 = samples[i] >> 8`, normalisasi `x = s24 / 2^23`, DC EMA `alpha=0,0005`, HPF14 orde-4 2-SOS, `K_cal = 10^(26/20) * 10^(offset_db/20)` (`19,95262315 Pa/FS` pada `offset=0`), A-weighting 4-SOS FP32, Z = output HPF14 × `K_cal`. | `ESP32/arduino/SUARA_ESP32S3_V7/acoustic_dsp.h` L22–358, `SUARA_ESP32S3_V7.ino` L147–190 & L379–425 |
| **F-05** | Terjadi **konflik dokumentasi pin di baseline `ESP32/`**: `ESP32/docs/HARDWARE_BRINGUP.md` menulis `INMP441 SCK=41, WS=1, SD=42`, sedangkan `pin_config.h`, `board_config.h`, dan `pinplanning.md` aktif memakai **`SCK=40, WS=41, SD=1`**. | Perbandingan langsung `HARDWARE_BRINGUP.md` L13–15 vs `pin_config.h` L26–28 |
| **F-06** | Pada tata letak provisional ESP-0100, slot microSD onboard (SDMMC 1-bit) memakai `CLK=GPIO39`, `CMD=GPIO38`, `D0=GPIO40` — **bertabrakan fisik** dengan V7 `INMP441 SCK=GPIO40`. `GPIO42` berstatus bebas (*spare*) dan bukan pin Flash/PSRAM/USB/strapping. | `ESP32/pinplanning.md` L103–154, `pin_config.h` L48–52 |
| **F-07** | Datasheet TDK INMP441 (Rev. 1.1): sensitivitas nominal `-26 dBFS @ 94 dB SPL (1 kHz, 1 Pa RMS)`, SNR `61 dBA` (~`33 dBA` EIN), AOP `120 dB SPL`, VDD `1,8–3,3 V` (tidak toleran 5 V), butuh pull-down `100 kΩ` di SD. | `ESP32/REFERENCES.md` §2.3, TDK INMP441 Datasheet |
| **F-08** | Di firmware V7, `SUARA_ENABLE_CAMERA_CV` saat ini bernilai `0` (mode dingin), namun inisialisasi `OV5640` (QVGA HW-JPEG di PSRAM, XCLK 20 MHz, pin `D0–D7, XCLK, PCLK, VSYNC, HREF, SIOD, SIOC`) sudah ada dan teruji pada sesi V7 sebelumnya. | `SUARA_ESP32S3_V7.ino` L56 & L237–286 |
| **F-09** | Jumlah rekaman reguler 62 hari pada interval 10 detik adalah tepat `62 × 24 × 3600 / 10` = **`535.680` rekaman**. Format V7 96 B/record akan memakan `51.425.280 B` (`49,04 MiB`) — **tidak muat** di LittleFS `9,875 MiB`. | Perhitungan eksak & `STORAGE_BUDGET.md` |
| **F-10** | Format V7 `storage_31d.h` tidak memiliki sinkronisasi `10 s`, dan audit 9 Des 2026 membuktikan bahwa jeda Wi-Fi memutus data 1 detik cloud sehingga penyimpanan lokal yang lengkap (termasuk `dom_hz` dan penandaan waktu valid/uptime) mutlak diperlukan. | `ESP32/ESP32 testing/audit_20261209/` |
| **F-11** | Dokumen `Metrik_Uji_Sonometri.docx` (B200) menyebut pengukuran `LAeq` selama **60 detik** untuk perbandingan terhadap SLM acuan. | `C:\Users\William Anthony\Downloads\Metrik_Uji_Sonometri.docx` (diaudit 9 Des 2026) |

---

## 2. ASUMSI REVERSIBEL (Dapat Diubah Tanpa Merombak Arsitektur)

| ID | Asumsi Kerja | Dasar & Alasan | Cara Mengubah / Memvalidasi |
| :--- | :--- | :--- | :--- |
| **A-01** | **Profil Pin SD (`PROVISIONAL`)**: Saat `SONOMETRI_ENABLE_SDMMC=1`, hanya `INMP441 SCK` dipindahkan dari `GPIO40` → **`GPIO42`**; `WS=41`, `DOUT=1`, kamera OV5640 tetap, `SD_CLK=39, CMD=38, D0=40`. | `GPIO42` bebas konflik & aman dari strapping/Flash/PSRAM. | Verifikasi kontinuitas PCB ESP-0100 saat daya mati; ubah konstanta di `sonometri_pins.h` bila revisi PCB berbeda. |
| **A-02** | **Format Kompak 14 B + Chunk 60 Rekaman (`SNM1`)**: Setiap chunk menyimpan 40 B header + `60 × 14 B` payload + 4 B CRC32 (`884 B`/chunk = `14,73 B`/rekaman), sehingga 62 hari = `7,53 MiB` (sisa ~`2,34 MiB` di LittleFS `9,875 MiB` untuk metadata/wear/rotasi). | Memenuhi seluruh field kontrak tanpa mengganti partisi `app3M_fat9M_16MB` atau mengorbankan validitas. | Ukuran chunk (`kRecordsPerChunk = 60`) dan batas file ring (`kMaxLittleFsChunks`) dapat disetel via `constexpr` di `sonometri_storage.h`. |
| **A-03** | **Ambang *Peak Quality* Dominan Hz (`6,0 dB` prominence terhadap median spektrum teragregasi 10 s, minimal level pita `> 25 dB SPL`)**: Di bawah ambang ini (misal white/pink noise datar atau diam), `dom_hz` ditandai `UNKNOWN` (`0xFFFF` di biner, kosong/UNKNOWN di CSV). | Mencegah angka frekuensi acak pada noise broadband atau `0 Hz` palsu. | Parameter ambang `kDomPeakProminenceDb = 6.0f` dapat disesuaikan dari uji lab dengan nada vs noise. |
| **A-04** | **Strategi Dual Storage (LittleFS Primer + microSD Salinan Asinkron Deduplicated)**: Rekaman reguler 10 s selalu ditulis ke LittleFS dulu (sumber utama lokal), lalu disalin asinkron per chunk ke microSD FAT32 menggunakan `record_id` unik yang sama. | Menjamin rekaman tidak hilang bila microSD dilepas, penuh, atau galat, sekaligus menyediakan ruang ekspor/cadangan 32 GB. | Dapat dibalik atau diperluas tanpa mengubah format rekaman `SNM1`. |
| **A-05** | **Antarmuka Diferensial `MIC-1M` & `MIC-10M`**: Menggunakan transceiver LVDS/RS-422 3.3 V (kandidat SN65LVDS31/32 atau MAX3490/ADM3075E 3.3 V) pada kabel STP Cat5e/Cat6 (`100–120 Ω` terminasi) — 3 pasang diferensial (`BCLK` keluar, `WS` keluar, `DATA` balik) + 1 pasang `3.3 V / GND` (atau `5 V` + LDO `3.3 V` lokal di kepala mic). | I²S CMOS single-ended tidak andal pada 10 m (`3,072 MHz` BCLK); referensi Analog AN-1177 & NXP UM11732. | Verifikasi osiloskop & uji pola bit + SLM acuan sebelum deploy lapangan 10 m. |
| **A-06** | **Gap B200 60 detik vs Varian 10 detik**: Varian SONOMETRI hanya menulis rekaman reguler **10 detik** (tidak menulis ringkasan 60 detik). Untuk pembandingan B200 60 detik, 6 rekaman 10 detik berturut-turut dapat digabung secara energi (*post-processing*) di skrip analisis eksternal, tetapi **dicatat sebagai gap kebutuhan TA yang butuh keputusan pembimbing**, bukan kepatuhan otomatis. | Sesuai perintah eksplisit prompt Bagian 3. | Keputusan TA: tetap 10 s murni dengan agregasi energi saat evaluasi B200, atau revisi spesifikasi B200. |
| **A-07** | **Status Kamera OV5640 di Varian SONOMETRI**: Default compile mendukung kamera (`SONOMETRI_ENABLE_CAMERA=1` dengan opsi tidur/standby hardware `0x3008` saat mode `PRECISION_SLM` agar tidak memanaskan board atau menaikkan noise floor). | Prompt meminta fungsi kamera tetap dipertahankan; uji SLM memisahkan hasil kamera off vs on. | Toggle via makro compile-time & kontrol runtime `/api/camera/ctrl?sleep=1`. |

---

## 3. BLOCKER FISIK & TINDAKAN TERTUNDA (Belum Dapat Dijalankan Tanpa Hardware / Izin)

| ID | Blocker / Batas Izin | Dampak terhadap Verifikasi | Status |
| :--- | :--- | :--- | :---: |
| **B-01** | **Larangan Flash Board / Akses Hardware Langsung Tanpa Izin**: Prompt melarang flash board, format kartu/LittleFS, mengubah deploy, atau mengirim data tanpa izin eksplisit. | Firmware `SONOMETRI_V1` dikompilasi dan diuji di host (C++ + Python), **belum di-flash dan belum diuji di board fisik**. | `TERTUNDA (BUTUH IZIN FLASH)` |
| **B-02** | **Verifikasi Fisik PCB ESP-0100 & Baseboard 38-Pin**: Belum ada pengukuran kontinuitas multimeter (daya mati) pada revisi PCB aktual untuk memastikan `SD_D0=GPIO40`, `GPIO42` bebas, dan pemetaan 38 pad baseboard kandidat Shopee. | Peta pin varian SD & kecocokan baseboard bertanda **`PROVISIONAL`**; **dilarang** memberi daya ke baseboard sebelum uji kontinuitas. | `BLOCKER FISIK` |
| **B-03** | **Tidak Ada SLM Acuan Terkalibrasi & Kalibrator IEC 60942**: Belum ada pengukuran akustik paralel dengan SLM acuan terkalibrasi (3 pengulangan/titik, A dan Z, kamera/Wi-Fi/SD on/off). | Akurasi akustik fisik dan kepatuhan IEC 61672 Class 1/2 **BELUM DIUJI** (tidak diklaim). | `BLOCKER FISIK` |
| **B-04** | **Link Diferensial `MIC-1M` & `MIC-10M` Belum Dirakit**: Transceiver LVDS/RS-422, kabel STP 1 m/10 m, dan kepala mic eksternal belum tersedia di meja uji. | Mode `MIC-1M` dan `MIC-10M` selesai pada level desain/wiring/budget timing, status uji fisik **`BELUM DIUJI`**. | `BLOCKER FISIK` |
| **B-05** | **Kartu microSDHC 32 GB & Uji Soak Fisik 62 Hari**: Uji 535.680 rekaman dijalankan lewat simulasi replay deterministik di host, bukan soak fisik 62 hari di flash/microSD nyata. | Replay 62 hari LULUS di host; soak hardware & perilaku SD fisik bertanda **`BELUM DIUJI`**. | `BLOCKER FISIK` |
| **B-06** | **Harga/Stok Live Shopee & Uji IP54 (IEC 60529)**: Tidak ada akses checkout/verifikasi stok real-time dan tidak ada uji debu/cipratan laboratorium terakreditasi. | Harga/stok ditandai *perlu cek langsung saat pembelian*; IP54 ditandai **TARGET desain**, bukan rating tersertifikasi. | `BLOCKER FISIK / IZIN` |
