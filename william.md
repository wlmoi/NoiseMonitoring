# Dokumentasi Teknis Lengkap SONOMETRI V7 (ESP32-S3, Memori 62 Hari, Pin Planning, Arsitektur Coding & Riset Lokasi)

**Proyek:** SONOMETRI — Instrumen Pemantau Kebisingan Mandiri (Target Desain IEC 61672-1 Kelas 1 & IEC 61260-1)  
**Institusi:** Sekolah Teknik Elektro dan Informatika (STEI), Institut Teknologi Bandung (ITB)  
**Web Produksi:** https://sonometri.vercel.app/  
**API Lokasi Cepat (`GET`):** https://sonometri.vercel.app/api/location  
**Inspektor Paket Live & Prometheus:** https://sonometri.vercel.app/api/metrics  
**Lokasi Source Web:** `ESP32/web/`  
**Lokasi Firmware Utama:** `ESP32/arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino`  

---

## 1. Audit Riil 26+ Jam & Perhitungan Konsumsi Memori (Lokal 62 Hari & Cloud 512 MiB)

Pengujian kontinu selama **26 jam** (`2026-12-03 09:42 UTC` hingga `2026-12-04 11:46 UTC`, dan berlanjut ke `1,932` rekaman pasca-upgrade 62 hari) pada board **ESP32-S3-WROOM-1-N16R8 CAM** yang terhubung langsung ke **Eduroam ITB** (`10.7.109.102`, RSSI `-44 dBm`) dan **Neon PostgreSQL (512 MiB Free Tier)** menghasilkan data terukur berikut:

### 1.1 Hasil Audit Terukur Aktual & Kapasitas Lokal 62 Hari
1. **Penyimpanan Lokal ESP32-S3 (`LittleFS`, kapasitas partisi `10,354,688 byte` = `9.87 MiB`)**
   - Jumlah rekaman tersimpan terverifikasi pasca-flash 62 hari: **`1,932` rekaman** (`1 rekaman/menit`, `100% synced`, `0` corrupt CRC32 — seluruh data historis tetap utuh!).
   - Ruang terpakai aktual: **`196,608 byte` (`192 KiB` = `1.90%`)**.
   - Ruang kosong tersisa: **`10,158,080 byte` (`9.69 MiB` = `98.10%`)**.
   - Kapasitas fisik mentah partisi:
     $$\text{Kapasitas Fisik} = \frac{10\,354\,688\text{ B}}{96\text{ B/rekaman}} = 107\,861\text{ rekaman} \approx \mathbf{74.9\text{ hari}}$$
   - **Kebijakan Ring Buffer 62 Hari Aktif (`storage_31d.h`):**
     $$N_{62\text{d}} = 62\text{ hari} \times 24\text{ jam} \times 60\text{ menit} = \mathbf{89\,280\text{ rekaman}}$$
     $$U_{62\text{d}} = 89\,280 \times 96\text{ byte} = 8\,570\,880\text{ byte} = \mathbf{8.17\text{ MiB}}\;\;(82.8\%\text{ dari }9.87\text{ MiB})$$
     $$\text{Cadangan Wear-Leveling Flash} = 9.87 - 8.17 = \mathbf{1.70\text{ MiB}}\;\;(17.2\%\text{ bebas})$$
   - Dengan demikian ESP32-S3 sanggup menyimpan **tepat 62 hari (2 bulan penuh)** data historis secara lokal walau internet mati total, tetap menyisakan `1.70 MiB` untuk *wear-leveling* LittleFS agar umur Flash panjang, dan data di Cloud Neon DB tetap tersimpan **permanen**.

2. **Penyimpanan Cloud (`Neon PostgreSQL`, batas gratis `512 MiB` = `536,870,912 byte`)**
   - Total baris setelah 26 jam uji awal: **`3,177` baris** (`2,888` baris dalam 24 jam).
   - Ukuran tabel `suara_readings` (heap + index): **`6,258,688 byte` (`5.97 MiB`)** -> rata-rata **`~1,970 byte/baris`** (baris spektrum penuh `oct31` + `fft96` + `wave64` JSONB + index).
   - Ukuran total database (termasuk catalog & WAL): **`14,311,424 byte` (`13.65 MiB` = `2.67%`)**.
   - Ruang kosong tersisa: **`498.35 MiB` (`97.33%`)**.

### 1.2 Rumus Matematis & Perbandingan Konsumsi Memori per Interval Waktu

Rumus umum konsumsi ruang per hari:
$$\text{Konsumsi/hari} = \left(\frac{86\,400}{\Delta t}\right) \times \bar{B}_{\text{baris}}$$

Rumus estimasi sisa hari pada batas gratis Neon `512 MiB` (sisa `498.35 MiB` ≈ `522.5 MB`):
$$\text{Sisa Hari} = \frac{\text{Ruang Kosong (Byte)}}{\text{Konsumsi/hari (Byte)}}$$

Untuk interval **1 detik konsisten** (`1_esp32s3`), firmware memakai **Mode Hibrida 5:1**:
- **4 dari 5 detik (`spec=COMPACT`)**: mengirim data skalar ringkas (`LAeq`, `LCeq`, `LZeq`, `LAFmax`, `LCpeak`, `L10`, `L50`, `L90`, `dom_hz`, `SRAM`, `PSRAM`, `RSSI`, `OLED`) ≈ **`180 byte/baris`**.
- **Setiap detik ke-5 (`spec=FULL`)**: melampirkan spektrum lengkap (`oct31` 31 pita + `fft96` 96 bin + `wave64` 64 titik) ≈ **`1,400 byte/baris`**.
- Rata-rata tertimbang:
$$\bar{B}_{\text{hibrida 1s}} = \frac{4 \times 180 + 1 \times 1\,400}{5} = \mathbf{424\text{ byte/baris}}$$
$$\text{Konsumsi/hari (1s hibrida)} = 86\,400 \times 424 = \mathbf{36.63\text{ MB/hari}}$$

| Interval Kirim ($\Delta t$) | Baris / Hari | Rata-rata Ukuran / Baris | Konsumsi / Hari | Konsumsi / 31 Hari | Daya Tampung Total |
| :--- | ---: | ---: | ---: | ---: | ---: |
| **1 Detik (Hibrida Aktif)** | `86,400` | `424 B` | `36.63 MB` | `1.14 GB` | **`~14.3 Hari`** (Cloud 512 MiB) |
| **1 Detik (Spektrum Penuh)** | `86,400` | `1,970 B` | `170.21 MB` | `5.28 GB` | `~3.0 Hari` (Cloud 512 MiB) |
| **5 Detik (Hibrida Batch)** | `17,280` | `630 B` | `10.89 MB` | `337.5 MB` | **`~45.7 Hari`** (Cloud 512 MiB) |
| **30 Detik (Spektrum Penuh)** | `2,880` | `1,970 B` | `5.67 MB` | `175.9 MB` | **`~90.2 Hari`** (Cloud 512 MiB) |
| **60 Detik (Cloud Spektrum)** | `1,440` | `1,970 B` | `2.84 MB` | `87.9 MB` | **`~180.5 Hari`** (Cloud 512 MiB) |
| **60 Detik (Cloud Skalar)** | `1,440` | `180 B` | `0.26 MB` | `8.04 MB` | **`~5.4 Tahun`** (Cloud 512 MiB) |
| **60 Detik (Lokal LittleFS)** | `1,440` | `96 B` biner | `0.138 MB` | `4.29 MB` *(62 Hari: `8.17 MiB`)* | **`Ring 62 Hari`** *(Fisik `74.9 Hari`)* |

> **Catatan Kuota Vercel Hobby Free Tier (`1,000,000` Serverless Invocations / bulan):**  
> Pada pengiriman 1-by-1 setiap **1 detik**, jumlah request adalah `86,400/hari` (`~11.5 hari` untuk 1 juta request). Untuk operasi 30+ hari penuh tanpa menyentuh kuota gratis Vercel, payload 1 detik dapat dikumpulkan dalam array `records: [...]` (batch 5–10 detik) karena endpoint `/api/ingest` sudah mendukung *batch array* secara native.

---

## 2. Hardware Utama & Pin Planning ESP32-S3-WROOM-1-N16R8 CAM (Zero-Conflict)

Seluruh pemetaan pin didefinisikan di [`ESP32/arduino/SUARA_ESP32S3_V7/pin_config.h`](ESP32/arduino/SUARA_ESP32S3_V7/pin_config.h) dan diverifikasi secara otomatis saat kompilasi melalui fungsi `constexpr` (`isSafePeripheralPin`, `isReservedFlashOrPsram`, `isStrappingPin`) serta `static_assert` sehingga mustahil terjadi bentrok pin di hardware.

### 2.1 Lima Pilar Perangkat Keras Aktif
1. **Sensor Akustik:** **INMP441** Digital MEMS Microphone (I2S 24-bit, `48 kHz`, SNR `61 dBA`, sensitivitas nominal `-26 dBFS @ 94 dB SPL`).
2. **Prosesor Utama:** **ESP32-S3-WROOM-1-N16R8 CAM** — Dual-Core **Xtensa LX7 240 MHz** + Hardware FP32 FPU + SIMD DSP + Wi-Fi 2.4 GHz (termasuk WPA2-Enterprise `eduroam`).
3. **Penyimpanan Lokal:** **Ring Buffer LittleFS 62 Hari** (`89,280` rekaman biner `96 B` = `8.17 MiB` di dalam partisi `9.87 MiB` SPI Flash `16 MiB`).
4. **Penyimpanan Cloud:** **Neon PostgreSQL 512 MiB Permanen** via Vercel Serverless (`https://sonometri.vercel.app/`).
5. **Penentu Lokasi Node:** **Wi-Fi BSSID Positioning (WPS) 5-Tier** tanpa GPS eksternal + 1 klik kunci GPS HP (`suara_wifi_anchors`).

### 2.2 Tabel Pin Planning Lengkap (Zero-Conflict)

| Modul / Subsistem | Sinyal / Fungsi | Pin ESP32-S3 | Keterangan Listrik & Integritas Sinyal | Status |
| :--- | :--- | :--- | :--- | :--- |
| **INMP441 (I2S0)** | `SCK` (BCLK `3.072 MHz`) | **`GPIO40`** | Clock bit I2S0 (`48 kHz × 32 bit × 2 ch`). Slot MicroSD tidak dipakai agar bebas bentrok. | **Aktif** |
| **INMP441 (I2S0)** | `WS` (LRCLK `48 kHz`) | **`GPIO41`** | Word Select kanal kiri (`L/R = GND` di modul INMP441). | **Aktif** |
| **INMP441 (I2S0)** | `SD` (DOUT 24-bit) | **`GPIO1`** | Data serial digital **wajib diberi resistor pull-down `100 kΩ` ke `GND`** untuk mencegah floating noise saat tidak ada frame. | **Aktif** |
| **INMP441 Power** | `VDD`, `GND`, `L/R` | **`3V3`**, **`GND`** | Wajib `3.3V` bersih (JANGAN hubungkan ke `5V`!). `L/R` ke `GND` memilih kanal Left. | **Aktif** |
| **OLED 1.3" SH1106** | `SDA` (Aux I2C) | **`GPIO47`** | Bus I2C bantu `400 kHz`, alamat `0x3C` (dapat berbagi dengan INA219 `0x40`, DS3231 `0x68`, BME280 `0x76`). | **Aktif** |
| **OLED 1.3" SH1106** | `SCL` (Aux I2C) | **`GPIO21`** | Clock I2C bantu; terisolasi penuh dari pin kamera (`GPIO4`/`GPIO5`). | **Aktif** |
| **Catu Daya (Power)** | `5V` USB-C / Adaptor | **`USB-C 5V`** / **`5V`**, **`GND`** | Minimal `5V 1A` stabil (disarankan adaptor USB-C 5V 2A). Regulator LDO on-board menurunkan ke `3.3V`. | **Aktif** |
| **Octal PSRAM 8 MiB** | `OPI_CS` / Data Bus | **`GPIO33 – GPIO37`** | Dipakai internal oleh chip Octal PSRAM `N16R8`. **DILARANG dipakai periferal luar!** | **Reserved** |
| **SPI Flash 16 MiB** | `QIO` Flash Bus | **`GPIO26 – GPIO32`** | Dipakai internal oleh memori program & partisi LittleFS `16 MiB`. **DILARANG!** | **Reserved** |
| **USB Native CDC** | `USB_D-` / `USB_D+` | **`GPIO19`, `GPIO20`** | Port pemrograman, debugging Serial `115200`, dan CLI terminal (`COM10`). | **Reserved** |
| **UART0 Debug** | `U0TXD` / `U0RXD` | **`GPIO43`, `GPIO44`** | Jalur UART0 boot ROM / serial bridge board. | **Reserved** |
| **Strapping Pins** | `BOOT` / `JTAG` / `LOG` | **`GPIO0, 3, 45, 46`** | Menentukan mode boot & tegangan Flash; dihindari agar boot selalu deterministik. | **Reserved** |
| **Ekspansi Opsional** | GPS / Modem 4G UART | `GPIO14` (RX), `GPIO2` (TX) | Siap pakai untuk modul GNSS `NEO-M8N` atau Modem 4G `SIM7600G-H` (`9600/115200 bps`). | Opsional |
| **Kamera OV5640** | DVP Parallel (`XCLK..D7`) | `GPIO4–13, 15–18` | Didefinisikan di `pin_config.h`, namun **COMPVIS dinonaktifkan** pada mode SLM murni agar daya & SRAM optimal. | Nonaktif |

---

## 3. Alokasi Tipe Data dan Memori ESP32-S3-WROOM-1-N16R8 CAM

ESP32-S3 memiliki prosesor dual-core **Xtensa LX7 240 MHz** dengan FPU perangkat keras khusus **`FP32`**, **Internal SRAM `512 KiB`**, **Octal PSRAM `8 MiB`**, dan **SPI Flash `16 MiB`**.

| Lapisan Memori | Kapasitas | Pemanfaatan Utama | Sisa Aman Terukur |
| :--- | :--- | :--- | :--- |
| **Internal SRAM** | `512 KiB` | GDMA I2S0, FFT 4096 (`48 KiB`), Filterbank 6 kHz FP64, Framebuffer OLED (`1 KiB`), Stack RTOS & Wi-Fi/TLS | `> 110 KiB` bebas (`87,860 B` global statis = `26%`) |
| **Octal PSRAM (OPI)** | `8.00 MiB` | LUT Jendela Hann, Welch PSD, Snapshot 4096-pt Core 0 -> Core 1 | `~7.85 MiB` bebas |
| **SPI Flash (App + LittleFS)** | `16.0 MiB` | Firmware App `1.28 MiB` (`40%` dari `3 MiB` slot), Partisi LittleFS `9.87 MiB` (Ring **62 Hari** maks `8.17 MiB`) | `9.69 MiB` bebas saat ini |
| **Partisi NVS** | `20 KiB` | Offset Kalibrasi dB (`FP32`), Urutan Prioritas Wi-Fi (PSK + Eduroam), State Sinkronisasi (`next_seq`, `sync_seq`) | Permanen saat daya mati |

### Rincian 9 Subsistem & Pemilihan Tipe Data
1. **Input I2S0 INMP441 (`int32_t`, 24-bit signed, Internal DRAM GDMA):** 16 deskriptor × 256 frame stereo = `85.3 ms` ring buffer (`2,048 B/deskriptor < 4,092 B` batas keras GDMA). Nilai 32-bit digeser `>> 8` untuk mengekstrak 24-bit signed, lalu dinormalisasi `× (1 / 2^23)`.
2. **Filter Bobot 48 kHz (`FP32 float`, Register FPU Core 0):** HPF Butterworth orde 4 (`14 Hz`) + bobot A/C/Z (`BiquadSosF32`) dieksekusi dalam 1 siklus FMA perangkat keras (**~15× lebih cepat** dari emulasi software `FP64`, galat maksimum `< 0.11 dB` sesuai batas Kelas 1).
3. **Filterbank 20–63 Hz & Energi Sesi (`FP64 double`, Internal SRAM):** Dijalankan setelah desimasi 8× ke `6 kHz`; mantissa 53-bit mencegah ketidakstabilan kutub IIR di `0.996` dan *floating-point drift* akumulasi energi `LAeq` selama berjam-jam.
4. **FFT 4096-Titik & Twiddle (`FP32 float`, Internal SRAM `48 KiB`):** Diletakkan di SRAM internal cepat sehingga FFT 4096 (`11.71875 Hz/bin`) selesai dalam `~9.2 ms` di Core 1.
5. **Hann LUT, Welch PSD, Snapshot (`FP32 float`, Octal PSRAM `8 MiB`):** Mengosongkan SRAM internal untuk tumpukan TCP/IP, WPA2-Enterprise (`eduroam`), dan mbedTLS HTTPS.
6. **Gelombang & Framebuffer OLED (`int8_t` & `uint8_t`, Internal SRAM `1 KiB`):** 64 titik gelombang ternormalisasi `[-120..120]` (dipetakan ke `0..100` ADC di grafik SLM web) + framebuffer SH1106 `128×64` tepat `1,024 byte`.
7. **Rekaman Lokal 62 Hari (`struct MeasurementRecord96` + `CRC32`, LittleFS `9.87 MiB`):** Format biner tetap `96 byte/menit` dengan penomoran urut `uint64_t` dan verifikasi IEEE 802.3 CRC32 (maks `89,280` rekaman = `8.17 MiB`).
8. **Telemetri Cloud & Web (`UTF-8 JSON` + `JSONB`, Vercel & Neon DB):** API `/api/ingest`, `/api/history`, `/api/location`, `/api/export.csv` (RFC 4180), dan `/api/metrics` (Inspektor Paket Live + Prometheus).
9. **Kalibrasi & Prioritas Wi-Fi (`FP32` + `UTF-8`, NVS Flash):** Tahan terhadap cabut-pasang power supply dan pembaruan firmware.

---

## 4. Arsitektur Coding & Pemahaman Kode End-to-End

Bagian ini menjelaskan secara menyeluruh bagaimana setiap file firmware ESP32-S3, backend Serverless Vercel/Neon, dan frontend Web bekerja sama secara end-to-end.

### 4.1 Peta Struktur File Proyek Aktif

```text
NoiseMonitoring/
├── william.md                                  # Dokumentasi teknis lengkap (file ini)
└── ESP32/
    ├── arduino/SUARA_ESP32S3_V7/               # Firmware Produksi ESP32-S3 (Arduino-ESP32 v3.3.12)
    │   ├── SUARA_ESP32S3_V7.ino                # Entrypoint: FreeRTOS Dual-Core, Wi-Fi Failover, Cloud 1s Push, CLI
    │   ├── pin_config.h                        # Peta GPIO Zero-Conflict + static_assert compile-time
    │   ├── acoustic_dsp.h                      # Engine DSP IEC 61672-1 & IEC 61260-1 (A/C/Z, Fast/Slow, 31-Band, FFT)
    │   ├── storage_31d.h                       # Ring Buffer Biner 96-Byte 62 Hari (LittleFS + CRC32 + NVS sync)
    │   ├── oled_display.h                      # Driver Layar OLED 1.3" SH1106 (I2C 400 kHz, 1 KiB framebuffer)
    │   ├── web_ui.h                            # Dashboard lokal darurat (mode AP/LAN offline di IP ESP32)
    │   └── avnet_v7.h                          # Header klasifikasi opsional (dinonaktifkan di mode SLM murni)
    └── web/                                    # Aplikasi Cloud Produksi (Root Directory Vercel: ESP32/web)
        ├── vercel.json                         # Konfigurasi routing API & header CORS / no-store
        ├── schema.sql                          # Skema DDL tabel PostgreSQL (suara_readings, suara_devices, suara_wifi_anchors)
        ├── lib/store.js                        # Abstraksi DB (Neon Postgres / SQLite) + 5-Tier Wi-Fi WPS Resolver + Nominatim
        ├── api/ingest.js                       # POST /api/ingest — terima paket 1s ESP32 (single & batch) + deduplikasi
        ├── api/history.js                      # GET /api/history — query grafik historis, status online & penggunaan storage
        ├── api/location.js                     # GET & POST /api/location — lokasi akurat 1-GET + kunci GPS HP (Tier 1)
        ├── api/metrics.js                      # GET /api/metrics — Dual-Mode: Inspektor Paket HTML vs Prometheus Grafana
        ├── api/export.js                       # GET /api/export.csv — unduh arsip permanen format CSV RFC 4180
        └── public/
            ├── index.html                      # SPA Responsive (Tab SLM, DATA, ABOUT + Interactive Pinout Zoom)
            └── assets/
                ├── itb-logo.png                # Logo resmi Institut Teknologi Bandung
                ├── stei-itb-logo.jpg           # Logo resmi STEI ITB
                └── esp32s3-pinout.jpg          # Diagram Pinout ESP32-S3-WROOM-1-N16R8 untuk Zoom Interaktif
```

### 4.2 Arsitektur Multitasking FreeRTOS Dual-Core (`SUARA_ESP32S3_V7.ino`)

Untuk menjamin akurasi sampling audio `48,000 Hz` tanpa pernah putus (*zero dropped frames*) meski sedang melakukan handshake TLS HTTPS atau scan Wi-Fi, pekerjaan dipecah ke **2 Core CPU** secara deterministik:

```mermaid
flowchart LR
  subgraph CORE0["CORE 0 (Real-Time Audio — Prioritas Tinggi)"]
    I2S["I2S0 GDMA 48 kHz\nGPIO40/41/1 (256 frame = 5.33 ms)"]
    DSP["audioDspTask (Prio 4, Stack 8 KiB)\nHPF 14 Hz -> A/C/Z FP32 -> Fast/Slow -> LAeq FP64"]
    I2S --> DSP
  end

  subgraph SHARED["Memori Bersama (PSRAM + Mutex/Atomic)"]
    SNAP["AcousticSnapshot + 4096-pt Buffer (PSRAM)"]
  end

  subgraph CORE1["CORE 1 (Spektrum, Jaringan, OLED, Storage)"]
    SPEC["spectrumTask (Prio 1, Stack 8 KiB)\nFFT 4096 + 31-Band Octave + Wave64"]
    CLOUD["cloudPushTask (Prio 1, Stack 10 KiB)\nvTaskDelayUntil(1000 ms) Keep-Alive HTTPS POST"]
    LOOP["loop() (Prio 1)\nOLED SH1106 + Wi-Fi Failover + LittleFS 1-Min + CLI"]
  end

  DSP --> SNAP
  SNAP --> SPEC
  SNAP --> CLOUD
  SNAP --> LOOP
```

Rincian masing-masing task pada `setup()` di [`SUARA_ESP32S3_V7.ino`](ESP32/arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino):
1. **`audioDspTask` (`"suara_audio"`, Core `0`, Priority `4`, Stack `8192 B`):**
   - Membaca buffer DMA I2S0 `256` frame (`5.33 ms`) secara blocking.
   - Setiap sampel diproses real-time oleh `AcousticMeter` (`acoustic_dsp.h`): HPF `14 Hz` -> bobot `A`, `C`, `Z` -> detektor Fast/Slow -> akumulasi energi 1 detik & sesi.
   - Mengisi ring buffer `4096` sampel di Octal PSRAM untuk disalin secara aman oleh `spectrumTask`.
2. **`spectrumTask` (`"suara_spec"`, Core `1`, Priority `1`, Stack `8192 B`):**
   - Mengambil snapshot `4096` sampel (`85.3 ms`), mengalikan dengan jendela Hann (LUT di PSRAM), dan menjalankan Radix-2 FFT `4096` titik (`~9.2 ms` di Internal SRAM).
   - Menggabungkan `5` pita rendah (`20–63 Hz`) dari filterbank IIR FP64 (desimasi `6 kHz`) dengan `26` pita tengah-tinggi (`80 Hz–20 kHz`) dari energi bin FFT menjadi **31 pita Sepertiga Oktaf** (`oct31`), merangkum spektrum **96 titik logaritmik** (`fft96`), menghitung **frekuensi puncak dominan** (`dom_hz`) via interpolasi parabolik, dan mengekstrak **64 titik gelombang** (`wave64`).
3. **`cloudPushTask` (`"suara_cloud"`, Core `1`, Priority `1`, Stack `10240 B`):**
   - Menggunakan **`vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(1000))`** untuk menjaga interval kirim presisi **1.00 detik** (bukan `delay(1000)` yang melenceng oleh latensi jaringan).
   - Menggunakan satu objek **`WiFiClientSecure` persistent Keep-Alive** sehingga handshake TLS tidak diulang setiap detik (latensi turun dari `~1.8 s` menjadi `~250–400 ms`).
   - **Strategi Hibrida 5:1:** Setiap 4 detik mengirim paket kompak skalar (`spec=COMPACT`), dan setiap detik ke-5 melampirkan `oct31`, `fft96`, `wave64` (`spec=FULL`).
   - Melakukan scan Wi-Fi BSSID sekitar secara berkala (`wifi_aps`: MAC, RSSI, channel, SSID) dan menyertakannya di payload agar backend menghitung lokasi presisi tanpa GPS.
4. **`loop()` (Core `1`, Priority `1`):**
   - Memperbarui layar **OLED SH1106** (`oled_display.h`) secara berkala (`~5 Hz`).
   - Menjalankan **Priority Wi-Fi Failover**: selalu memprioritaskan SSID tersimpan (hotspot pribadi / Wi-Fi utama), dan hanya memakai **Eduroam ITB** (`WPA2-Enterprise PEAP/MSCHAPv2`) sebagai *fallback urutan terakhir*.
   - Menjalankan **`ensureDnsServers()`** (`<lwip/dns.h>`): apabila DHCP hotspot HP/Windows memberikan `dns0 = 0.0.0.0`, firmware otomatis menyuntikkan DNS `1.1.1.1` & `8.8.8.8` agar `sonometri.vercel.app` selalu bisa di-resolve.
   - Setiap `60 detik`, memanggil `storage.append(rec)` untuk menulis 1 rekaman biner `96 byte` ke Ring Buffer **62 hari** di LittleFS dan menyinkronkan rekaman offline yang belum terkirim.
   - Melayani perintah CLI Serial `115200 bps` (`storage`, `ip`, `wifi_list`, `cal <offset>`, `reboot`).

### 4.3 Algoritma DSP Akustik (`acoustic_dsp.h`)

1. **Konversi Digital 24-bit ke Tekanan Suara (Pascal):**
   $$x_{\text{norm}}[n] = \frac{\text{raw}_{32}[n] \gg 8}{2^{23}}, \qquad p[n] = x_{\text{norm}}[n] \cdot \frac{1}{10^{-26/20}} \cdot 10^{\Delta_{\text{cal}}/20}$$
   dengan sensitivitas nominal INMP441 `-26 dBFS @ 1 Pa RMS (94 dB SPL)` sehingga `base_pa_per_norm = 19.952623 Pa/FS`, dan referensi tekanan udara $p_0 = 20\,\mu\text{Pa}$.
2. **Filter Pembobot Frekuensi (SOS Biquad `48 kHz`):**
   - **Front-End Z-Weighting:** Butterworth HPF orde-4 di `14 Hz` (membuang DC offset tanpa mengganggu pita `20 Hz`, galat `0.00222 dB`).
   - **A-Weighting (`BiquadSosF32`):** Cascade 3 seksi SOS (`20.6 Hz`, `107.7 Hz`, `737.9 Hz`, `12.194 kHz`), galat digital `<= 0.0064 dB` (FP64) / `<= 0.11 dB` (FP32 FPU).
   - **C-Weighting (`BiquadSosF32`):** Cascade 2 seksi SOS (`20.6 Hz`, `12.194 kHz`), galat digital `<= 0.0022 dB`.
3. **Detektor Pembobot Waktu & Metrik Energi:**
   - **Fast ($\tau = 0.125\text{ s}$) & Slow ($\tau = 1.0\text{ s}$):** Filter eksponensial orde-1 atas $p_A^2[n]$ dengan $\alpha = 1 - e^{-1/(f_s \tau)}$.
   - **Level Ekivalen ($L_{Aeq,T}$):**
     $$L_{Aeq,T} = 10 \log_{10}\!\left(\frac{1}{N}\sum_{n=1}^{N}\frac{p_A^2[n]}{p_0^2}\right)$$
   - **Persentil Statistik ($L_{10}, L_{50}, L_{90}, L_{95}$):** Dihitung dari histogram beresolusi halus (`0.2 dB/bin`) atas sampel $L_{AF}$ sehingga kebutuhan RAM konstan ($O(1)$) meski berjalan berbulan-bulan.
   - **Indikator Diagnostik:** `LF Ratio = LCeq - LAeq` (mendeteksi dominasi bass/mesin kendaraan berat), `Crest Factor = LCpeak - LCeq` (mendeteksi bunyi impulsif/klakson), dan `SEL (LAE)` untuk dosis paparan bunyi.

### 4.4 Mesin Penyimpanan Ring Buffer 62 Hari (`storage_31d.h`)

Setiap menit, struct padat `MeasurementRecord96` (`#pragma pack(push, 1)`, dijamin `static_assert(sizeof == 96)`) ditulis langsung pada indeks slot melingkar di `/suara_v7_31d.bin`:

```cpp
// Indeks slot melingkar memastikan ukuran file maksimal selalu <= 8.17 MiB (62 hari)
const uint32_t slot   = static_cast<uint32_t>((rec.seq - 1u) % 89280u);
const size_t   offset = static_cast<size_t>(slot) * 96u;
```

- **Field Integritas:** `magic = 0x53555637 ("SUV7")`, `version = 7`, `seq` (`uint64_t` monotonik sebagai kunci deduplikasi), `epoch_s`, `laeq/lceq/lzeq/laf_max/lc_peak`, dan `crc32` (IEEE 802.3 polinomial `0xEDB88320` atas byte `0..91`).
- **Tahan Mati Listrik:** State `next_seq`, `sync_seq`, dan `rec_cnt` disimpan di partisi **NVS** (`suara_sync`). Saat boot, `begin()` membaca ulang rekaman terakhir dan memverifikasi CRC32 agar penomoran `seq` tidak pernah mundur atau menimpa data valid.

### 4.5 Arsitektur Backend Serverless & Frontend Web (`ESP32/web/`)

1. **`lib/store.js` (Lapisan Data & Geolocation Engine):**
   - Otomatis memilih **Neon PostgreSQL** (`@neondatabase/serverless` via `POSTGRES_URL`) di Vercel, atau **SQLite WAL** (`suara_7d.sqlite`) saat uji lokal.
   - Menjalankan migrasi tabel otomatis (`suara_readings`, `suara_devices`, `suara_wifi_anchors`).
   - Menjalankan **5-Tier Hybrid Location Resolver** + **OpenStreetMap Nominatim** reverse geocoding (mengubah koordinat menjadi nama jalan & gedung).
2. **`api/ingest.js` (`POST /api/ingest`):**
   - Menerima payload tunggal (`1_esp32s3`, `device_id: sonometri-esp32s3-01`) maupun array batch (`records: [...]`).
   - Menyimpan ke database Neon PostgreSQL sekaligus menormalisasi identitas node `sonometri-esp32s3-01` & sumber `1_esp32s3`.
3. **`api/history.js` (`GET /api/history?range=...&date=...&tz=WIB`):**
   - Mengembalikan ringkasan status online, data terbaru lengkap (`oct31`, `fft96`, `wave64`), deret waktu grafik (`1h`, `24h`, `7d`, `31d`, `all`), **agregasi SQL Diurnal 24 Jam per tanggal & zona waktu lokal (`WIB`, `WITA`, `WIT`, `UTC`)** dengan daftar tanggal terekam (`available_dates`) dan indikator kelengkapan 24/24 jam, serta statistik kapasitas storage.
4. **`api/location.js` (`GET /api/location` & `POST /api/location`):**
   - `GET`: langsung mengembalikan JSON lokasi node paling akurat beserta alamat jalan dan tautan OpenStreetMap.
   - `POST`: menyimpan jangkar GPS satelit HP (`±5–10 m`) ke `suara_wifi_anchors` yang diikat ke seluruh BSSID Wi-Fi di sekitar ESP32 (Tier 1).
5. **`api/metrics.js` (`GET /api/metrics`):**
   - **Browser (`Accept: text/html`):** merender **SONOMETRI Inspektor Paket Live** dalam waktu lokal **WIB** (paket JSON yang dikirim ESP32 vs tabel data yang diterima & disimpan Cloud + aliran 15 paket terakhir real-time).
   - **Prometheus / Grafana (`Accept: text/plain` atau `?format=prometheus`):** mengembalikan metrik gauge standar **`sonometri_laeq_db`, `sonometri_lceq_db`, `sonometri_lzeq_db`, `sonometri_dom_hz`, `sonometri_sram_free_bytes`, `sonometri_psram_free_bytes`** berlabel `{device="sonometri-esp32s3-01",source="1_esp32s3"}`.
6. **`api/export.js` (`GET /api/export.csv`):**
   - Mengekspor data historis dalam format CSV standar **RFC 4180** (tersedia pilihan 24 Jam, 7 Hari, 31 Hari, dan Semua Data Permanen).
7. **`public/index.html` (Frontend SPA Responsif):**
   - **Tema ITB & STEI ITB:** Biru ITB (`#003d82` / `#00529b`), Cyan STEI (`#0284c7`), dengan warna peringatan **Oranye (`55–70 dBA`)** dan **Merah (`>= 70 dBA`)** yang dipertahankan sebagai indikator baku mutu Kepmen LH 48/1996.
   - **Tab `SLM`:** 5 grafik Canvas 2D responsif berskala Y & X lengkap + tooltip sentuh/hover, termasuk **Spektrum Sepertiga Oktaf 31 Pita dalam `dBA`** (menerapkan tabel resmi IEC 61672-1 `OCT_A_WEIGHT` dengan hover `dBA` & `dBZ`), serta **Gelombang Audio ADC `0` hingga `100`** berlabel osiloskop **`25 Bit/Div`** dan **`16 Sample/Div`**.
   - **Tab `DATA`:** Peta OpenStreetMap interaktif + tombol *Kunci Lokasi GPS HP* (`POST /api/location`), pemantau kapasitas memori, dan ekspor CSV.
   - **Tab `ABOUT`:** Konten edukatif terstruktur dalam dropdown rapi (*Hardware & Pin Planning Zoom Interaktif*, *Cara Kerja End-to-End*, *Diagram Arsitektur*, *Alokasi Tipe Data & Memori*, *Konsumsi Memori per Waktu*, *Riset Lokasi Node*, *Baku Mutu Kepmen LH 48/1996*), dengan kartu **Tim Pengembang SONOMETRI STEI ITB** selalu tampil di luar dropdown.

### 4.6 Cara Kerja Profil Diurnal 24 Jam (WIB), Pemilih Tanggal, Identitas `1_esp32s3`, dan Inspektor Paket `/api/metrics`

1. **Mengapa Diurnal 24 Jam Menggunakan Agregasi SQL Langsung & Zona Waktu Lokal (`WIB`)?**
   - Pada interval pengiriman **1 detik (`1_esp32s3`)**, satu hari penuh berisi **`86,400` baris**. Jika browser hanya mengambil `LIMIT 1200` baris terbaru, jendela waktunya hanya mencakup **20 menit terakhir**, bukan 24 jam penuh. Selain itu, server Vercel berjalan di zona waktu **UTC (GMT+0)** yang selisih 7 jam dari **WIB (`Asia/Jakarta`, GMT+7)**.
   - Oleh karena itu, fungsi `queryDiurnalProfile(dateParam, tzParam)` di [`ESP32/web/lib/store.js`](ESP32/web/lib/store.js) mengeksekusi agregasi energi akustik **langsung di Neon PostgreSQL** menggunakan konversi zona waktu asli `recorded_at AT TIME ZONE $1` (pilihan aman `WIB` / `Asia/Jakarta`, `WITA` / `Asia/Makassar`, `WIT` / `Asia/Jayapura`, dan `UTC`):
     $$L_{Aeq,h} = 10 \log_{10}\!\left(\frac{1}{N_h}\sum_{i=1}^{N_h} 10^{L_{Aeq,i}/10}\right), \qquad h \in \{0, 1, \dots, 23\}$$
   - Query pertama mengambil daftar **`available_dates`** (hingga **62 tanggal terakhir**) lengkap dengan jumlah jam terekam (`hours_recorded` dari `0` sampai `24`) dan `LAeq` harian.
   - Query kedua menghitung `LAeq`, `Min`, `Maks`, dan jumlah sampel untuk setiap jam `00:00–23:59` pada tanggal yang dipilih (atau gabungan `all`).
   - Di frontend ([`ESP32/web/public/index.html`](ESP32/web/public/index.html)), pengguna dapat memilih **tanggal tertentu** dari dropdown `#diurnalDateSel` dan **zona waktu lokal** dari `#tzSel` (default otomatis **`WIB`**). Bila seluruh 24 jam pada tanggal tersebut sudah terisi (`hours_recorded >= 24`), lencana otomatis menampilkan **`24 dari 24 Jam Lengkap (AMAN)`** sebagai bukti rekaman diurnal 24 jam penuh yang sah untuk asesmen Kepmen LH 48/1996.

2. **Cara Kerja Inspektor Paket Live (`/api/metrics`) & Format Prometheus `sonometri_*`:**
   - Endpoint [`ESP32/web/api/metrics.js`](ESP32/web/api/metrics.js) memeriksa header `Accept` dan query `?format=prometheus`:
     - **Mode Browser (`Accept: text/html`):** mengirim halaman **SONOMETRI Inspektor Paket** menggunakan `String.raw` (mencegah kerusakan karakter escape regex di dalam template literal JS). Script browser melakukan `fetch('/api/history?range=1h&limit=30&tz=WIB')` setiap **1 detik**, menampilkan:
       1. **Paket JSON Terakhir yang Dikirim ESP32-S3** (dengan timestamp lokal `WIB` + UTC, `device_id: "sonometri-esp32s3-01"`, `source_mode: "1_esp32s3"`, metrik akustik, memori, dan lokasi).
       2. **Tabel Data Terakhir yang Diterima dan Disimpan Cloud** (penjelasan parameter dalam bahasa sederhana).
       3. **Aliran 15 Paket Masuk Terakhir (Live 1 Detik)** lengkap dengan jarak antar paket (`~1.00 dtk`), status spektrum (`Full FFT 96` / `Skalar 1s`), RSSI, dan sumber `1_esp32s3`.
     - **Mode Grafana / Prometheus (`?format=prometheus` atau `Accept: text/plain`):** mengeluarkan metrik gauge standar **`sonometri_laeq_db`**, **`sonometri_lceq_db`**, **`sonometri_lzeq_db`**, **`sonometri_dom_hz`**, **`sonometri_sram_free_bytes`**, dan **`sonometri_psram_free_bytes`** berlabel `{device="sonometri-esp32s3-01",source="1_esp32s3"}`.

3. **Standarisasi Identitas `sonometri-esp32s3-01` & Sumber `1_esp32s3` Tanpa Menghapus Data Lama:**
   - Firmware ESP32-S3 ([`SUARA_ESP32S3_V7.ino`](ESP32/arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino)) mengirim `device_id: "sonometri-esp32s3-01"` dan `source_mode: "1_esp32s3"`.
   - Di backend [`ESP32/web/lib/store.js`](ESP32/web/lib/store.js), fungsi `cleanDeviceId()` dan `cleanSourceMode()` menormalisasi baris historis lama saat dibaca sehingga seluruh ribuan baris data uji 26+ jam tetap utuh, menyatu dalam grafik diurnal & ekspor CSV, dan konsisten tampil sebagai `sonometri-esp32s3-01` / `1_esp32s3`.

4. **Cara Kerja Grafik Tren Time Series End-to-End & Osiloskop Gelombang Audio ADC `0–100`:**
   - **Time Series End-to-End (`queryTimeSeriesBucketed` di `lib/store.js` & `drawTimeSeries` di `index.html`):**
     - Untuk rentang `1H`, `6H`, `24H`, `7D`, `31D`, dan `ALL`, backend mengeksekusi agregasi *time-bucketing* energi langsung di Neon PostgreSQL (`10s`, `60s`, `240s`, `1800s`, `7200s`, `3600s` per bucket, maks `600` titik) sehingga grafik **selalu membentang penuh dari awal hingga akhir rentang waktu** (tidak terpotong 20 menit terakhir oleh `LIMIT`). Sementara 25 baris mentah 1 detik terbaru tetap dikirim di `recent_rows` untuk tabel log dan `/api/metrics`.
     - Di kanvas, batas visual ditampilkan secara berlapis: **zona arsiran Kepmen LH 48/1996** (`< 55 dBA` biru lembut, `55–70 dBA` oranye lembut, `>= 70 dBA` merah lembut), **garis batas 55 & 70 dBA**, **garis batas `LAeq Maks` dan `LAeq Min` aktual**, **bingkai batas awal–akhir waktu**, *header* rentang `WIB`, serta **crosshair interaktif** (garis vertikal & horizontal saat hover).
   - **Gelombang Audio Waktu Nyata ADC `0` hingga `100` (`drawWaveform` di `index.html`):**
     - 64 titik sampel gelombang dari ESP32 dinormalisasi secara *auto-gain* terhadap puncak blok aktif ke skala `0` hingga `100` (`25 Bit/Div` vertikal, `16 Sample/Div` horizontal) sehingga osilasi aktif menyapu penuh garis-garis pembagi horizontal (`0, 25, 50, 75, 100`).
     - Setiap titik sampel digambar dengan **batang vertikal (*stem*) yang menyambung langsung ke garis horizontal tengah (`50`)**, titik penanda di setiap sampel (biru/oranye/merah sesuai simpangan), serta **crosshair vertikal & horizontal** saat kursor diarahkan ke gelombang.

---

## 5. Evolusi & Perubahan Lengkap dari Folder `Software/` (Tim TA Tahun Lalu) ke `ESP32/` (SONOMETRI V7 Terbaru)

Sistem tahun lalu yang tersimpan di folder [`Software/`](Software/) (`edge.cpp`, `main.py`, `octave_filter.py`, dan hasil audit [`Software/sekar.md`](Software/sekar.md)) memiliki arsitektur berbasis **ESP32-S3 + Raspberry Pi + MQTT/InfluxDB/Grafana** serta beberapa keterbatasan dan bug akustik kritis. Pada folder [`ESP32/`](ESP32/) (**SONOMETRI V7**), seluruh arsitektur dirombak total menjadi instrumen **1-board mandiri berstandar desain IEC 61672-1 Kelas 1**.

### 5.1 Tabel Perbandingan Komprehensif (`Software/` vs `ESP32/` SONOMETRI V7)

| Aspek Teknis | Sistem Lama — Folder `Software/` (TA Tahun Lalu) | Sistem Baru — Folder `ESP32/` (SONOMETRI V7 Terbaru) | Dampak Peningkatan |
| :--- | :--- | :--- | :--- |
| **Arsitektur Komputasi** | **2 Perangkat Wajib:** ESP32-S3 (`edge.cpp` Single-Core `80 MHz`) hanya streaming audio mentah `24,032 B/125 ms` via USB Serial ke **Raspberry Pi** (`main.py` Python + SciPy). | **100% Standalone 1-Board ESP32-S3 (`240 MHz` Dual-Core FreeRTOS):** Core 0 khusus Real-Time I2S+DSP, Core 1 khusus FFT 4096, OLED, LittleFS, & Cloud HTTPS. | Menghilangkan Raspberry Pi sepenuhnya -> hemat daya, biaya turun drastis, bebas crash/reboot Pi & kabel USB putus. |
| **Pin Planning & Stabilitas INMP441** | `SCK=39, WS=9, SD=15` tanpa pull-down; di `sekar.md` sering *floating* menghasilkan *random white noise* atau nol total (`NO DATA`). | `SCK=GPIO40, WS=GPIO41, SD=GPIO1` + **wajib resistor pull-down `100 kΩ` (`GPIO1`->`GND`)** + cek bentrok otomatis `static_assert` di `pin_config.h`. | Sinyal I2S 24-bit bersih, zero-conflict terhadap Flash/PSRAM/USB/OLED. |
| **Kalibrasi Sensitivitas (`-3.01 dB` Bug)** | `MIC_OFFSET_DB = 0.0` di `main.py` membandingkan RMS ke dBFS puncak -> seluruh hasil bacaan meleset **`-3.01 dB` terlalu rendah**. | Konversi Pascal akurat (`base_pa_per_norm = 19.952623 Pa/FS`) + kalibrasi offset dB tersimpan permanen di NVS Flash. | Menghilangkan galat sistematis `-3.01 dB`. |
| **Akurasi Bobot Frekuensi A & C** | Pembobotan dilakukan secara kasar pada tabel 1/3 oktaf; **tabel C-Weighting di `main.py` salah di atas `1.6 kHz`** (galat hingga **`+8.2 dB` di `20 kHz`**!). | **Cascade Filter SOS Biquad 48 kHz domain waktu** (`acoustic_dsp.h`) sesuai IEC 61672-1: galat digital A `<= 0.0064 dB`, C `<= 0.0022 dB`, Z `<= 0.00222 dB`. | Memenuhi target presisi filter digital IEC 61672-1 Kelas 1 pada `20 Hz–20 kHz`. |
| **Filterbank 1/3 Oktaf 31 Pita (`20–63 Hz`)** | `main.py` memotong per blok 1 detik dan **mereset state filter orde-6 tiap detik** -> pita rendah `20–63 Hz` turun **`-1.5 dB`** akibat transien. | **Filterbank Multi-Rate Stateful Kontinu:** pita `20–63 Hz` berjalan kontinu tanpa reset pada `FP64` (desimasi `6 kHz`), dipadukan dengan FFT `4096` titik (`80 Hz–20 kHz`) + bobot dBA resmi IEC. | Respons frekuensi rendah akurat tanpa artefak transien tiap detik. |
| **DMA Buffer & Risiko Hilang Sampel** | DMA `8 × 512` (`85 ms`) lebih pendek dari frame `125 ms` di CPU `80 MHz` single-core -> berisiko kehilangan sampel saat loop sibuk. | **I2S0 GDMA `16 × 256` frame (`5.33 ms/chunk`, ring `85.3 ms`)** di **Core 0 Priority 4 (`240 MHz`)** terisolasi total dari Wi-Fi/TLS di Core 1. | **Zero dropped samples** meski sambil kirim HTTPS 1 detik & scan Wi-Fi. |
| **Penyimpanan Offline Lokal** | **Tidak ada di ESP32** (bila koneksi USB ke Pi terputus, data langsung hilang). | **Ring Buffer Biner 96-Byte 62 Hari (`LittleFS`, `89,280` rekaman = `8.17 MiB`)** berintegritas IEEE CRC32 + sinkronisasi otomatis saat online kembali. | Tahan mati internet hingga **2 bulan penuh (62 hari)** tanpa kehilangan data. |
| **Konektivitas, Cloud & Database** | `MQTT localhost:1883` -> InfluxDB -> Grafana lokal (butuh setup server manual, tidak otomatis bisa diakses publik). | **Direct HTTPS POST 1.0 Detik (`1_esp32s3`)** via TLS Keep-Alive ke **Vercel Serverless + Neon PostgreSQL 512 MiB** (`https://sonometri.vercel.app/`), **Priority Wi-Fi Failover** (Hotspot utama -> `Eduroam ITB` terakhir) + DNS fallback `1.1.1.1`/`8.8.8.8`. | Akses publik dari HP/laptop di mana saja, sinkronisasi real-time 1 detik & arsip permanen. |
| **Deteksi Lokasi Node** | Wajib modul **GPS NEO-6M eksternal** (`/dev/ttyAMA0`, interval 300s) yang gagal mengunci satelit di dalam ruangan/gedung. | **5-Tier Hybrid Wi-Fi BSSID Positioning (WPS)** bawaan ESP32-S3 (`±35 m` di Labtek VIII STEI ITB, Rp 0 biaya) + 1 klik *Kunci Lokasi GPS HP* (`±5–10 m`) + `GET /api/location` + alamat OpenStreetMap Nominatim. | Lokasi akurat bahkan di dalam ruangan/lab tanpa antena GPS tambahan (pin UART `GPIO14/2` tetap siap untuk GNSS/Modem 4G luar ruang). |
| **Tampilan Alat & Dashboard Web** | Tidak ada layar langsung di alat; visualisasi hanya plot Matplotlib statis / Grafana terpisah; zona waktu tidak terkelola untuk asesmen harian. | **OLED 1.3" SH1106** live di alat + **Web SPA Responsif ITB/STEI** (Tab `SLM` + Time Series End-to-End berzona Kepmen LH + Osiloskop ADC 0–100; Tab `DATA` + **Diurnal 24 Jam WIB + Pemilih Tanggal 62 Hari** + CSV RFC 4180; Tab `ABOUT` + **Pin Planning Zoom Interaktif**; `/api/metrics` dual-mode Inspektor Paket & Prometheus `sonometri_*`). | Siap pakai untuk edukasi, presentasi TA, dan asesmen kebisingan 24 jam Kepmen LH 48/1996. |

### 5.2 Ringkasan File Kunci yang Digantikan
- `Software/edge.cpp` (ESP32 USB streamer 80 MHz) -> digantikan oleh [`ESP32/arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino`](ESP32/arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino), [`pin_config.h`](ESP32/arduino/SUARA_ESP32S3_V7/pin_config.h), [`storage_31d.h`](ESP32/arduino/SUARA_ESP32S3_V7/storage_31d.h), dan [`oled_display.h`](ESP32/arduino/SUARA_ESP32S3_V7/oled_display.h).
- `Software/main.py` & `Software/octave_filter.py` (Python DSP di Raspberry Pi) -> seluruh algoritma DSP dipindahkan native ke C++ di [`ESP32/arduino/SUARA_ESP32S3_V7/acoustic_dsp.h`](ESP32/arduino/SUARA_ESP32S3_V7/acoustic_dsp.h) dengan perbaikan penuh bug `-3.01 dB`, C-weighting `20 kHz`, dan kontinuitas filter `20–63 Hz`.
- Pipeline lokal `MQTT -> InfluxDB -> Grafana` -> digantikan oleh backend Serverless cloud modern di [`ESP32/web/`](ESP32/web/) (tetap menyediakan endpoint Prometheus `/api/metrics?format=prometheus` bila ingin dihubungkan kembali ke Grafana!).

---

## 6. Riset Deteksi Lokasi Node Tanpa GPS (Wi-Fi BSSID vs IP vs Modem 4G)

### 6.1 Mengapa IP Eduroam Menunjuk ke Gedebage Padahal Alat di ITB Ganesha?
Saat ESP32-S3 terhubung ke **`eduroam`** di Kampus ITB Ganesha, alamat IP keluar publiknya adalah blok IP publik ITB (`167.205.0.x`). Database GeoIP (MaxMind / Vercel Edge) memetakan blok BGP/gateway sentral ITB ke titik routing di **Bandung Timur (sekitar Gedebage, `-6.9419, 107.68947`)**, yang meleset sekitar **10.3 km** dari lokasi fisik alat di **Labtek VIII STEI ITB Ganesha (`-6.89056, 107.61083`)**. Artinya, **IP Geolocation semata tidak dapat diandalkan untuk lokasi presisi node**.

### 6.2 Solusi yang Diterapkan: 5-Tier Hybrid Wi-Fi Positioning System (WPS — BSSID + RSSI)
Tanpa menambah perangkat keras GPS atau modem apa pun, ESP32-S3 memindai seluruh Access Point (AP) di sekitarnya dan membaca **alamat MAC unik (BSSID)** beserta **kuat sinyal (`RSSI`)** dan kanal radio. Hasil scan riil dari ESP32-S3 mendeteksi `ITB Guest`, `eduroam`, `ITB Hotspot`, `ITB IoT` (`-45` hingga `-47 dBm`) dan **`Hotspot LSKK`** (`-59 dBm`) yang merupakan penanda khas lingkungan **Labtek VIII / LSKK STEI ITB Ganesha**.

Pipeline **5-Tier Hybrid Location Resolver** di [`ESP32/web/lib/store.js`](ESP32/web/lib/store.js):
1. **Tier 1 (Self-Learning GPS Anchor + BSSID `suara_wifi_anchors`):** Saat operator menekan tombol *Kunci Lokasi GPS HP* di tab `DATA`, koordinat satelit HP (`±5–10 m`) diikat permanen ke seluruh BSSID yang sedang terbaca ESP32 di Neon DB.
2. **Tier 2 (Google Geolocation API — Opsional):** Jika `GOOGLE_GEOLOCATION_API_KEY` diisi di Vercel Env -> akurasi **`15–35 m`** global di dalam ruangan.
3. **Tier 3A & 3B (BeaconDB `POST` + Mylnikov `GET` — Gratis Tanpa API Key):** Triangulasi open-source multi-BSSID ke `https://api.beacondb.net/v1/geolocate` (penerus Mozilla MLS) dan fallback `GET` ke `https://api.mylnikov.org/geolocation/wifi`.
4. **Tier 4 (RSSI-Weighted Campus Wi-Fi Fingerprint Registry):** Pembobotan `10^((RSSI+100)/20)` terhadap jangkar kampus ITB Ganesha:
   - `Hotspot LSKK` / `Labtek VIII STEI` -> **`-6.89056, 107.61083`** (akurasi **`±35 m`**)
   - `ITB Hotspot` / `ITB Guest` / `ITB IoT` -> **`-6.89148, 107.61066`** (akurasi **`±120 m`**)
5. **Tier 5 (Vercel Edge IP Geolocation Fallback):** Hanya dipakai bila node berada di jaringan baru yang BSSID-nya belum dikenali (`~5–10 km`), ditampilkan transparan dengan radius akurasi pada peta OpenStreetMap.

Semua tier dilengkapi **OpenStreetMap Nominatim Reverse Geocoding (`GET`)** untuk mengubah koordinat menjadi nama gedung, jalan, kelurahan, dan kota secara otomatis.

### 6.3 Jawaban Pertanyaan Sekar EL23: *"Kalau Kita Pakai Modem, Apakah Modem Bisa Jadi Pendeteksi Lokasi Node (Pengganti GPS)?"*

Jawabannya **bergantung pada jenis modem 4G/LTE yang digunakan**:

| Opsi Modem / Metode | Cara Kerja | Akurasi Lokasi | Bisa Menggantikan GPS? | Catatan Teknis |
| :--- | :--- | :--- | :--- | :--- |
| **1. Modem MiFi / Router 4G Biasa** *(ESP32 hanya konek Wi-Fi ke MiFi)* | Backend hanya melihat IP publik CGNAT operator & 1 BSSID MiFi yang ikut berpindah | **`10 – 150 km`** (sering menunjuk Jakarta/Surabaya!) | **TIDAK** | Lebih meleset dibanding IP Eduroam; MiFi tidak meneruskan info menara BTS ke ESP32. |
| **2. Modem 4G Serial/AT (`SIM7600`, `A7670E`, `EC200U`) via Cell-ID** | ESP32 membaca `MCC`, `MNC`, `LAC`, `Cell-ID` BTS lewat AT command (`AT+CPSI?`), lalu query ke BeaconDB / OpenCellID | **`100 – 500 m`** (urban) / `1–3 km` (rural) | **PARSIAL** *(level kelurahan/ruas jalan)* | Tanpa antena GPS; bekerja di dalam ruangan selama ada sinyal 4G. |
| **3. Modem 4G Built-in GNSS (`SIM7600G-H` / `EC25-E` + Antena GNSS)** | Chip modem punya penerima satelit **GPS + GLONASS + BeiDou** internal (`AT+CGPSINFO`) | **`2 – 5 m`** | **YA (100% Pengganti GPS Terpisah)** | Solusi terbaik untuk pinggir jalan raya: 1 modul memberi **Internet 4G + Lokasi Satelit Presisi** via `GPIO14/GPIO2`. |
| **4. Wi-Fi BSSID Positioning (WPS) Bawaan ESP32-S3** *(Sudah Aktif!)* | ESP32 memindai BSSID router sekitar + RSSI -> 5-Tier Hybrid Resolver | **`5 – 120 m`** | **YA untuk kampus & perkotaan** | **Rp 0 biaya tambahan**, bekerja di dalam ruangan, sudah aktif di SONOMETRI V7. |

### 6.4 Cara Mengambil Lokasi Node dengan 1 Panggilan `GET` Mudah

```bash
curl https://sonometri.vercel.app/api/location
```

Contoh respons JSON terverifikasi live:
```json
{
  "ok": true,
  "device_id": "sonometri-esp32s3-01",
  "lat": -6.89056,
  "lon": 107.61083,
  "accuracy_m": 35,
  "source": "Wi-Fi WPS Fingerprint STEI ITB",
  "city": "Labtek VIII STEI ITB Ganesha, Bandung",
  "address": "Jalan II ITB, Lebak Siliwangi, Coblong, Kota Bandung, Jawa Barat",
  "client_ip": "167.205.0.210",
  "osm_url": "https://www.openstreetmap.org/?mlat=-6.89056&mlon=107.61083#map=17/-6.89056/107.61083"
}
```

---

## 7. Optimasi Transfer Jaringan (>98% Lebih Hemat) & Arsitektur Database High-Egress (>5 GB/Bulan — Oracle Cloud Always Free TimescaleDB 10 TB/Bulan)

### 7.1 Akar Masalah Alert Neon `96% Public Network Transfer (4.8 GB dalam 4 Hari)`
Pada 4 Desember 2026, Neon Free Tier (`5 GB/bulan` public network transfer) mengirim peringatan `96%` padahal total ukuran database aktual di disk hanya **`17.49 MiB`** (`9,177` baris, `3.42%` dari 512 MiB). Rasio `4,800 MB / 17.5 MB = 274×` disebabkan oleh 4 faktor arsitektur polling sebelumnya:
1. Dashboard polling `/api/history` **setiap 1 detik** tanpa berhenti saat tab di-minimize.
2. Setiap 1 detik, `getLatestLocationFull()` mengunduh **60 baris lengkap** (termasuk `oct31` + `fft96` + `wave64` JSONB ≈ `~120 KB/detik`) dan `queryReadings('1h', 40)` mengunduh **40 baris JSONB lagi** (`~80 KB/detik`) ditambah agregasi `points` + `diurnal` + `storage_stats` (`~45 KB/detik`).
3. Header `Cache-Control: no-store` di `vercel.json` menonaktifkan **Vercel Edge CDN Cache** sepenuhnya.
4. Total transfer keluar dari database mencapai **`~245 KB/detik` (`~882 MB/jam` per 1 tab browser terbuka!)** -> hanya butuh 5–6 jam pemantauan aktif untuk menghabiskan kuota `5 GB/bulan`.

> **Mengapa Rotasi Multi-Akun Neon Ditolak:** Memecah 1 database ke beberapa email mahasiswa melanggar *Terms of Service* Neon (berisiko *suspend*), menyebabkan *split-brain* (riwayat grafik dan diurnal 24 jam terputus-putus), dan tidak menyelesaikan akar masalah (`~36 GB/bulan` tetap menghabiskan 4 akun × 5 GB di pertengahan bulan).

### 7.2 Solusi Lapis Ganda yang Langsung Diadaptasi di `ESP32/web/`

#### Lapis 1 — Penghematan Egress Database **98.9%** (Langsung Aktif Hari Ini)
Seluruh endpoint di [`ESP32/web/lib/store.js`](ESP32/web/lib/store.js), [`ESP32/web/api/history.js`](ESP32/web/api/history.js), [`ESP32/web/api/location.js`](ESP32/web/api/location.js), [`ESP32/web/api/metrics.js`](ESP32/web/api/metrics.js), [`ESP32/web/vercel.json`](ESP32/web/vercel.json), dan [`ESP32/web/public/index.html`](ESP32/web/public/index.html) telah dioptimalkan:
1. **Query Geo 1-Baris (`queryLatestGeoRowOnly`):** Mengganti `queryReadings('24h', 60)` (`~120 KB` & error `404` bila alat offline >24 jam) menjadi `SELECT geo_* ... WHERE geo_lat IS NOT NULL ORDER BY ... LIMIT 1` (**`~0.2 KB`**, hemat **99.8%**, cache **60 detik**, selalu HTTP 200!).
2. **Pemisahan Skalar vs Spektrum (`queryRecentScalar` + `queryLatestSpectrumOnly`):** Tabel 25 log & `/api/metrics` hanya menarik kolom skalar (tanpa `oct31`/`fft96`/`wave64` JSONB, **97% lebih kecil**), sementara spektrum hanya ditarik **1 baris terbaru (`LIMIT 1`, cache 4 detik)**.
3. **Cache Multi-Tier (L1 Memori Lambda + L2 Upstash Redis Opsional `200 GB/bulan` Gratis + L3 Vercel Edge CDN `s-maxage`):**
   - `GET /api/history?mode=live`: `public, s-maxage=2, stale-while-revalidate=6` (`~1.8 KB` saja!)
   - `GET /api/history?mode=full`: `public, s-maxage=10, stale-while-revalidate=30`
   - `GET /api/location`: `public, s-maxage=30, stale-while-revalidate=120`
   - `GET /api/metrics`: `public, s-maxage=2, stale-while-revalidate=8`
   - Bila 100 pengguna membuka dashboard bersamaan, **Vercel Edge CDN menyerap 99% trafik** sehingga PostgreSQL hanya disentuh 1 kali per jendela TTL!
   - Jika `UPSTASH_REDIS_REST_URL` & `UPSTASH_REDIS_REST_TOKEN` diisi di Vercel Env, cache L2 lintas-instance (**200 GB/bulan gratis**) langsung aktif tanpa perlu tambah library npm.
4. **Polling 2-Kecepatan + Page Visibility Pause (`document.hidden`):**
   - Saat tab di-minimize / layar mati -> **0 byte/detik**.
   - Saat tab `SLM` terbuka: tick live ringan `mode=live` (`~1.8 KB`) tiap **2.5 detik**, sinkronisasi penuh (`mode=full`) tiap **20 detik** (atau langsung saat ganti rentang/tanggal/zona waktu).
   - **Hasil:** Transfer DB turun dari **`~882 MB/jam`** menjadi **`~6.8 MB/jam`** (`~13 MB/hari` / **`~0.4 GB/bulan`** untuk 2 jam pemantauan harian = **hemat >98.9%**).

#### Lapis 2 — Siap Migrasi 1-Langkah ke Database >5 GB/Bulan (**Oracle Cloud Always Free PostgreSQL 16 + TimescaleDB — `10 TB/Bulan` Gratis!**)

| Alternatif Database (>5 GB Egress, 2026) | Engine | Kuota Transfer / Egress Gratis | Kapasitas & Limit | Kesesuaian untuk SONOMETRI |
| :--- | :--- | :--- | :--- | :--- |
| **1. Oracle Cloud Always Free (Pilihan Utama)** | **PostgreSQL 16 + TimescaleDB + PgBouncer** | **`10 TB / bulan` GRATIS (`2,000×` Neon!)** | 4 ARM Ampere OCPU, `24 GB RAM`, `200 GB` block storage | **Terbaik (Drop-in 0 ubah SQL):** Hypertable, kompresi kolumnar ~90%, Continuous Aggregates, backup lokal $0 egress. |
| **2. Cloudflare R2 + D1** | Object Storage + SQLite | **`$0` Unlimited egress (R2)**; 5M read/hari (D1) | 10 GB R2 + 5 GB D1 | Cocok bila ingin simpan file audio WAV mentah + SQLite ringan. |
| **3. Aiven Free PostgreSQL** | Managed PostgreSQL | Transfer jaringan termasuk (tanpa batas 5 GB) | 1 GB disk, 1 GB RAM, maks 20 koneksi | Drop-in managed Postgres tanpa kelola VM (pause saat idle). |
| **4. Upstash Redis (Cache Depan DB)** | Serverless Redis | **`200 GB / bulan` GRATIS (`40×` Neon)** | 500k commands/bulan | Sudah terintegrasi native di `lib/store.js` sebagai cache L2! |
| **5. Azure for Students (GitHub Pack)** | Managed Postgres / Linux VM | Kredit mahasiswa `$100/tahun` (email `.ac.id`) | Fleksibel | Opsi resmi mahasiswa ITB tanpa kartu kredit. |
| **6. Neon Launch Plan (Berbayar)** | Managed PostgreSQL | `500 GB / bulan` | Usage-based | Skalasi instan tanpa migrasi bila tetap di Neon. |

### 7.3 Kit Deployment & Migrasi Siap Pakai (`ESP32/web/infra/oracle-timescaledb/`)
Seluruh adaptor kode di [`ESP32/web/lib/store.js`](ESP32/web/lib/store.js) sudah mendukung **deteksi otomatis TimescaleDB**, **PgBouncer transaction pooling**, **`DATABASE_CA_CERT` TLS**, dan **`STORAGE_LIMIT_MB`** dinamis. Kit deployment tersedia langsung di repositori:
- [`ESP32/web/infra/oracle-timescaledb/docker-compose.yml`](ESP32/web/infra/oracle-timescaledb/docker-compose.yml): PostgreSQL 16 + TimescaleDB + PgBouncer (TLS port `6432`) + kontainer backup harian lokal tanpa egress.
- [`ESP32/web/infra/oracle-timescaledb/init-timescaledb.sql`](ESP32/web/infra/oracle-timescaledb/init-timescaledb.sql): Hypertable 7 hari, kompresi otomatis >7 hari (~90% hemat disk), Continuous Aggregates (`sonometri_1m`, `sonometri_1h`), dan indeks parsial geo/spektrum.
- [`ESP32/web/infra/oracle-timescaledb/migrate-from-neon.sh`](ESP32/web/infra/oracle-timescaledb/migrate-from-neon.sh): Skrip migrasi 1-perintah (`pg_dump` dari Neon -> `pg_restore` ke OCI TimescaleDB -> verifikasi jumlah baris & timestamp).

**Langkah Cutover ke Oracle Cloud Always Free (`ap-singapore-1`) Tanpa Downtime Kode:**
1. Provision VM Always Free ARM (`VM.Standard.A1.Flex`, region **Singapore `ap-singapore-1`**) + reservasi Static Public IP + buka port `6432` (TLS).
2. Jalankan `docker compose up -d` di folder `ESP32/web/infra/oracle-timescaledb/`.
3. Jalankan `bash migrate-from-neon.sh` untuk memindahkan seluruh `9,177+` baris historis + jangkar Wi-Fi BSSID.
4. Di **Vercel Project Settings -> Environment Variables**, ubah:
   - `DATABASE_URL=postgres://sonometri:<PASS>@<OCI_STATIC_IP>:6432/sonometri?sslmode=require`
   - `STORAGE_LIMIT_MB=20480` (20 GiB)
   - *(Opsional)* `UPSTASH_REDIS_REST_URL` & `UPSTASH_REDIS_REST_TOKEN` untuk cache L2 global.
5. Redeploy -> selesai! Dashboard otomatis menampilkan backend **`PostgreSQL TimescaleDB High Egress`** dengan kuota **`10 TB/bulan`**.

### 7.4 Jenis Server & Database Aktif Saat Ini — Mengapa Vercel Serverless + Neon PostgreSQL Menjadi Pilihan Terbaik

Berikut adalah spesifikasi **server backend & database yang sedang aktif berjalan di produksi (`https://sonometri.vercel.app/`)** beserta alasan teknis berbasis riset mengapa kombinasi ini dipilih sebagai arsitektur terbaik untuk platform IoT akustik multi-node **SONOMETRI**:

| Lapisan Backend | Teknologi Aktif Saat Ini | Spesifikasi Teknis | Mengapa Dipilih Sebagai Pilihan Terbaik |
| :--- | :--- | :--- | :--- |
| **Web & API Server** | **Vercel Serverless Functions + Global Edge Network CDN** | Runtime Node.js 22 ESM, HTTPS TLS 1.3 otomatis, Edge PoP Singapore (`sin1`), `Cache-Control: public, s-maxage` | **Zero-maintenance & auto-scaling:** Tidak perlu sewa/rawat server Linux atau renew sertifikat SSL manual, auto-deploy instan dari GitHub `main`, dan Edge CDN menyerap **99% pembacaan dashboard** saat banyak pengguna membuka web bersamaan. |
| **Database Utama (Aktif)** | **Neon Serverless PostgreSQL 16** | PostgreSQL 16 penuh (`512 MB` Free Tier), JSONB, SQL `AT TIME ZONE 'Asia/Jakarta'`, SSL/TLS wajib | **PostgreSQL sejati tanpa beban admin:** Mendukung SQL analitik lengkap (persentil `L10/L50/L90`, agregasi diurnal 24 jam WIB langsung di database, penyimpanan array spektrum `oct31` & `fft96` via JSONB), *branching*, dan setelah optimasi hemat egress **98.9%** (`~0.4 GB/bulan`), kuota gratisnya bertahan penuh sepanjang bulan. |
| **Inspektor & Observabilitas** | **Dual-Mode `/api/metrics` (HTML Live Inspector + Prometheus OpenMetrics)** | Live streaming 1 detik WIB + format teks `text/plain; version=0.0.4` | Satu endpoint melayani dua fungsi: tampilan visual inspektor paket real-time di browser sekaligus sumber scrape standar industri untuk **Grafana / Prometheus**. |
| **Lapisan Cache L2 (Opsional)** | **Upstash Serverless Redis (REST)** | **`200 GB/bulan`** transfer gratis (`40×` Neon Free), 500k commands/bulan | Sudah terintegrasi native di `ESP32/web/lib/store.js` via `fetch()` tanpa dependensi tambahan — tinggal isi ENV bila trafik publik melonjak tinggi. |
| **Jalur Skala >5 GB/Bulan (Siap Pakai)** | **Oracle Cloud Always Free (ARM Ampere) + PostgreSQL 16 + TimescaleDB + PgBouncer** | 4 OCPU ARM, 24 GB RAM, **`10 TB/bulan` egress gratis (`2.000×` Neon)** | Karena backend aktif sudah memakai **PostgreSQL standar**, migrasi ke skala kampus/kota (>10 node aktif 24/7) cukup ganti 1 variabel `DATABASE_URL` — **0 baris SQL diubah**, lengkap dengan kompresi kolumnar ~90% dan *Continuous Aggregates*. |

**Ringkasan Keputusan Arsitektur (Kenapa Bukan Firebase / Supabase / VPS Murah?):**
- **vs Firebase / Firestore (NoSQL):** Tidak memiliki SQL native untuk agregasi diurnal 24 jam lintas zona waktu (`AT TIME ZONE`), sulit melakukan perhitungan statistik `L10/L50/L90` dan ekspor CSV terstruktur, serta biaya *document reads* melonjak cepat pada data sensor 1 detik (`86.400` baris/hari).
- **vs Supabase Free:** Sama-sama membatasi egress `5 GB/bulan` dan menonaktifkan project otomatis setelah 7 hari tidak aktif (*auto-pause*), sedangkan **Neon Serverless PostgreSQL** langsung bangun (*cold-start* <500 ms) otomatis pada permintaan HTTP berikutnya.
- **vs VPS Manual sejak Awal:** Untuk fase riset & demonstrasi kampus, **Vercel + Neon** memberikan keandalan produksi HTTPS 24/7 dengan biaya `$0` dan perawatan nol, sementara kit **Oracle Cloud Always Free TimescaleDB (`10 TB/bulan`)** sudah tersedia di `ESP32/web/infra/oracle-timescaledb/` kapan pun sistem ingin diskalakan ke puluhan titik sensor permanen.

---

## 8. Node 2 Raspberry Pi 4 (`sonometri-rpi4-01` / `2_rpi4`) & Arsitektur Multi-Node End-to-End

Untuk mendukung pemantauan kebisingan di beberapa titik sekaligus, ditambahkan **Node 2 mandiri berbasis Raspberry Pi 4** di folder [`Rpi4/`](Rpi4/) yang memiliki **100% paritas fitur & DSP IEC 61672-1 Kelas 1** dengan Node 1 ESP32-S3 dan langsung terhubung ke dashboard cloud yang sama (`https://sonometri.vercel.app/`):

- **Pin Planning Lengkap:** [`Rpi4/pinplanning.md`](Rpi4/pinplanning.md) — Hardware I2S native BCM2711 via overlay kernel bawaan Bookworm (`dtparam=i2s=on`, `dtoverlay=googlevoicehat-soundcard`, tanpa kompilasi DKMS!): `SCK=GPIO18 (Pin 12)`, `WS=GPIO19 (Pin 35)`, `SD=GPIO20 (Pin 38)` + **wajib resistor pull-down `100 kΩ` ke `GND` (Pin 39)**, `VDD=3.3V (Pin 1)`, plus OLED 1.3" SH1106 opsional pada `I2C1 SDA=GPIO2 (Pin 3) / SCL=GPIO3 (Pin 5)` dan fallback otomatis ke USB mic (`--input auto`).
- **Paritas DSP 1:1 (`Rpi4/sonometri_dsp.py`):** Menggunakan koefisien SOS Biquad 48 kHz & filterbank 6 kHz FP64 stateful kontinu yang identik dengan `acoustic_dsp.h`. Uji mandiri 1 kHz `94.0 dB SPL` terverifikasi: **`LAeq = 93.98 dBA`, `LCeq = 93.98 dBC`, `LZeq = 93.98 dBZ`, `dom = 1000.2 Hz`, `oct1k = 94.0 dB`** (galat `-0.02 dB`).
- **Offline 62 Hari, WPS BSSID, OLED & Systemd:** [`Rpi4/storage_local.py`](Rpi4/storage_local.py) (SQLite WAL 62 hari + backfill otomatis), [`Rpi4/wifi_wps.py`](Rpi4/wifi_wps.py) (scan `nmcli`/`iw` -> `wifi_aps`), [`Rpi4/oled_sh1106.py`](Rpi4/oled_sh1106.py), [`Rpi4/sonometri_node.py`](Rpi4/sonometri_node.py), dan installer 1-perintah [`Rpi4/setup_rpi4.sh`](Rpi4/setup_rpi4.sh).
- **Dukungan Multi-Node di Web Cloud (`ESP32/web/`):** Backend (`lib/store.js`, `api/history.js`, `api/export.js`, `api/metrics.js`) dan header web (`#nodeSel`) kini mendukung pemisahan data per node (**`Node 1: ESP32 S3 (1_esp32s3)`**, **`Node 2: Raspberry Pi 4 (2_rpi4)`**, maupun **`Semua Node`**) lengkap dengan grafik, diurnal 24 jam WIB, peta lokasi, ekspor CSV, dan metrik Prometheus multi-node.

---

## 9. Referensi Resmi & Standar Acuan

### 9.1 Standar Akustik, Regulasi, & Perangkat Keras
1. **Keputusan Menteri Negara Lingkungan Hidup No. KEP-48/MENLH/11/1996** tentang Baku Tingkat Kebisingan: https://medialab.co.id/docs/2022/04/KEPMEN-LH_48-1996.pdf
2. **IEC 61672-1:2013** — *Electroacoustics — Sound level meters — Part 1: Specifications*: https://webstore.iec.ch/publication/5708
3. **IEC 61260-1:2014** — *Electroacoustics — Octave-band and fractional-octave-band filters — Part 1: Specifications*: https://webstore.iec.ch/publication/5063
4. **WHO Environmental Noise Guidelines for the European Region (2018)**: https://www.who.int/europe/publications/i/item/9789289053563
5. **SNI 8427:2017** — *Pengukuran Tingkat Kebisingan Lingkungan* (Badan Standardisasi Nasional).
6. **BeaconDB Wireless Geolocation API (Ichnaea / MLS Successor)**: https://beacondb.net/
7. **OpenStreetMap Nominatim Reverse Geocoding API**: https://nominatim.org/release-docs/latest/api/Reverse/
8. **Espressif ESP32-S3 Technical Reference Manual**: https://www.espressif.com/sites/default/files/documentation/esp32-s3_technical_reference_manual_en.pdf

### 9.2 Referensi Resmi Arsitektur Backend, Server, & Database Cloud
9. **Vercel Serverless Functions & Edge Network Caching (`s-maxage`, `stale-while-revalidate`)**: https://vercel.com/docs/edge-network/caching
10. **Neon Serverless PostgreSQL Architecture & Free Tier Specifications**: https://neon.tech/docs/introduction/plans
11. **PostgreSQL 16 Official Documentation (`AT TIME ZONE`, `JSONB`, & `pg_stat_statements`)**: https://www.postgresql.org/docs/current/pgstatstatements.html
12. **Prometheus / OpenMetrics Exposition Format Specification (`/api/metrics`)**: https://prometheus.io/docs/instrumenting/exposition_formats/
13. **Upstash Serverless Redis Pricing & REST API (`200 GB/mo` Free Bandwidth)**: https://upstash.com/docs/redis/overall/pricing
14. **Oracle Cloud Infrastructure (OCI) Always Free Resources (`10 TB/mo` Outbound Transfer & Ampere A1)**: https://docs.oracle.com/en-us/iaas/Content/FreeTier/freetier_topic-Always_Free_Resources.htm
15. **TimescaleDB Official Documentation (Hypertables, Compression, & Continuous Aggregates)**: https://docs.timescale.com/use-timescale/latest/continuous-aggregates/

## Update William: ESP32 Testing Sonometri (5 Desember 2026)

Saya menyiapkan firmware khusus untuk membandingkan Sonometri berbasis ESP32-S3 dan INMP441 dengan SLM acuan. Kode uji berada di [ESP32 Testing](ESP32/ESP32%20testing/README.md), terpisah dari firmware utama. Dashboard uji berjalan melalui Wi-Fi lokal perangkat tanpa cloud. Firmware uji tidak menulis profil kalibrasi dan tidak mengakses histori LittleFS.

- **Pengukuran.** Setiap sesi mencatat ID uji, bentuk gelombang, setelan frekuensi generator, jarak, target dBZ dan offset. Firmware menghitung LAeq, LCeq dan LZeq dari energi selama 60 detik. Hasil bisa disimpan sebagai CSV per detik dan ringkasan titik uji, termasuk flag clipping dan gangguan I2S.
- **Prosedur.** Modul memuat lima skenario: latar, titik kontrol 1 kHz, linearitas terhadap level, respons frekuensi, dan pengaruh jarak. [Matriks pengujian](ESP32/ESP32%20testing/Matriks_Uji_Frekuensi.csv) berisi 31 titik rencana dari 20 Hz sampai 20 kHz. Rentang utama proyek adalah 63 Hz sampai 8 kHz. Frekuensi di luar rentang itu bersifat eksplorasi.
- **Penilaian.** Bandingkan level prototipe dengan acuan pada interval dan pembobotan yang sama. Panel menilai tiap titik dengan batas galat dan ketidakpastian yang dimasukkan. Hasilnya tidak menetapkan kelas instrumen. Modul menjelaskan cara memilih SLM acuan, cek dengan kalibrator, dan menandai titik yang tidak bisa diverifikasi.
- **Status.** Pemeriksaan sintaks compiler ESP32 dan lima tes logika penilaian lulus. Build penuh, flash ke perangkat, pengukuran fisik, dan evaluasi kelas alat belum terverifikasi. Angka di matriks adalah rencana, bukan hasil pengukuran.

---

## 10. Master Dokumentasi Latensi End-to-End, Properti Sistem, Peta Memori, DSP, & Backend (Audit Riil 8 Desember 2026)

Bagian ini merangkum seluruh angka **latensi aktual**, **properti perangkat keras & perangkat lunak**, **alokasi serta pengukuran memori riil**, **parameter DSP akustik**, dan **spesifikasi API backend** dari sistem **SONOMETRI V7** yang terverifikasi berjalan langsung di produksi (`https://sonometri.vercel.app/`, Node 1 `sonometri-esp32s3-01` MAC `28:84:85:8c:02:f0`, build `Dec 8 2026 11:16:47`, lokasi terdeteksi `Labtek VIII STEI ITB Ganesha, Bandung`).

### 10.1 Breakdown Latensi End-to-End (Mikrofon MEMS → DSP → OLED → Cloud → Browser)

| Tahap Pipeline | Lokasi Eksekusi | Interval / Periode | Latensi Tipikal | Keterangan Teknis |
| :--- | :--- | :--- | :--- | :--- |
| **1. Akuisisi Audio I2S0 GDMA** | ESP32-S3 Core 0 (`audioDspTask`) | Blok `512` sampel (`48 kHz`) | **`10.67 ms`** (`85.33 ms` ring 16×256) | Mode Stereo Both 32-bit slot (24-bit efektif INMP441), zero sample drop. |
| **2. DSP Bobot A/C/Z & Detektor Waktu** | ESP32-S3 Core 0 (FPU FP32 & FP64) | Setiap blok `10.67 ms` | **`< 0.8 ms` CPU** (Fast `125 ms`, Slow `1000 ms`, `LAeq` `1000 ms`) | HPF Butterworth orde 4 `14 Hz` + filter bobot A/C/Z IEC 61672 + integrasi FP64. |
| **3. FFT 4096 Titik & 31 Pita Oktaf** | ESP32-S3 Core 1 (`fftTask`) | Jendela `4096 / 48000` | **`85.33 ms`** jendela + **`6–12 ms`** komputasi | Resolusi `df = 11.71875 Hz`, 3-point log-parabolic `< 0.3 Hz`, 20–63 Hz via desimasi `6 kHz` FP64. |
| **4. Layar OLED 1.3" SH1106** | ESP32-S3 (`refreshOledDisplay`) | **`125 ms` (`8 FPS`)** | **`~100 – 135 ms`** dari suara nyata | Bus Aux I2C `400 kHz` (`GPIO47/21`, `0x3C`). Pergantian Page 1 (Spektrum+Wave) ↔ Page 2 (SLM+IP) tiap `4.000 ms`. |
| **5. Web Server Lokal ESP32-S3** | ESP32-S3 (`http://<IP_LOKAL>/`) | Permintaan HTTP lokal LAN | **`~150 – 300 ms`** | Membaca langsung dari RAM ESP32-S3 melalui LAN/SoftAP tanpa internet. |
| **6. Ring Buffer Lokal LittleFS** | ESP32-S3 Flash (`storage_31d.h`) | **`60.000 ms` (1 menit)** | `< 5 ms` tulis CRC32 (`96 B`) | Rekaman permanen 62 hari berputar (`89.280` record = `8.17 MiB`) saat offline maupun online. |
| **7. HTTPS Cloud Ingest (Skalar)** | ESP32-S3 (`cloudPushTask`) → Vercel → Neon | **`1.000 ms` (1 detik)** | **`~120 – 350 ms`** RTT (`POST 200 OK`) | TLS 1.3 Keep-Alive ke `/api/ingest`. Interval kedatangan riil terukur di server: **`0.80s – 1.28s`** (rata-rata `~0.99s`). |
| **8. HTTPS Cloud Ingest (Spektrum Penuh)** | ESP32-S3 (`tick_cnt % 5 == 0`) | **`5.000 ms` (5 detik)** | **`~5.0 s`** siklus refresh spektrum | Melampirkan `oct31` (31 pita), `fft96` (96 bin), dan `wave64` (64 titik) tiap 5 detik demi hemat DB & egress **98.9%**. |
| **9. Pemindaian Lokasi Wi-Fi WPS** | ESP32-S3 → `/api/ingest` → BeaconDB/ITB | **`30.000 ms` (30 detik)** | Cache lokasi **`60 s`** (`s-maxage=30`) | Mengirim daftar `wifi_aps` (BSSID + RSSI) untuk resolusi Labtek VIII tanpa GPS. |
| **10. Vercel Edge CDN + Browser Live Tick** | Vercel Edge (`sin1`) → Browser (`index.html` & `/api/metrics`) | **`1.000 ms` polling** (`s-maxage=1`) | **Total Web Skalar: `~1.5 – 2.5 s`**<br>**Total Web Spektrum: `~5.0 – 6.0 s`** | Otomatis jeda (**`0 B/s`**) saat tab browser tersembunyi (`document.hidden`). Full history sync tiap `20.000 ms` (`s-maxage=10`). |

> **Mengapa OLED Lebih Cepat dari Web Cloud?** OLED menyegarkan layar **8 kali per detik (`125 ms`)** langsung dari memori internal ESP32-S3 lewat kabel I2C (`~0.12 s` latensi), sedangkan Web Cloud melewati `POST HTTPS` 1 detik → penulisan **Neon PostgreSQL** → cache **`1 s`** Vercel Edge CDN → `fetch()` browser 1 detik (total `~1.5–2.5 s` untuk angka dBA/Hz dan `~5 s` untuk array spektrum penuh).

---

### 10.2 Properti Lengkap Hardware, Firmware, & Jaringan

| Kategori | Properti | Nilai / Spesifikasi Aktual |
| :--- | :--- | :--- |
| **Node 1 (Aktif)** | Board & MCU | `ESP32-S3-WROOM-1-N16R8 CAM` (`QFN56 rev v0.2`, Dual-Core Xtensa LX7 `240 MHz`, FPU FP32, Vector SIMD) |
| **Identitas Node 1** | `device_id` / `source_mode` / MAC | `sonometri-esp32s3-01` / `1_esp32s3` / `28:84:85:8c:02:f0` |
| **Build FQBN** | Arduino-CLI Target | `esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CPUFreq=240` |
| **Node 2 (Siap Pakai)** | SBC & Identitas | `Raspberry Pi 4 Model B` (BCM2711 Quad-Core Cortex-A72 `1.5 GHz`), `sonometri-rpi4-01` / `2_rpi4` (`Rpi4/`) |
| **Sensor Akustik** | Mikrofon Digital MEMS | `TDK InvenSense INMP441` (`48 kHz`, `24-bit`, sensitivitas `-26 dBFS @ 94 dB SPL`, `SNR 61 dBA`, `AOP 120 dB SPL`, `I2S0 SCK=40, WS=41, SD=1` + `100 kΩ` pull-down) |
| **Display Lokal** | Layar OLED | `1.3" SH1106 128×64` monokrom (`I2C 400 kHz`, alamat `0x3C`, `SDA=GPIO47`, `SCL=GPIO21`, auto hot-plug probe tiap `3 s`) |
| **Kamera & CV** | OV5640 (`SUARA_ENABLE_CAMERA_CV`) | `0` (Nonaktif / Cool Audio-Only Mode untuk suhu rendah & SRAM maksimal) |
| **Wi-Fi Radio** | Standar, Daya, & Failover | `2.4 GHz 802.11 b/g/n`, TX `15 dBm`, `WiFi.setSleep(false)`, Priority Multi-PSK (`ssid`, `psk2`, `psk3`) → Enterprise EAP (`PEAP`/`TTLS` `eduroam`), scan anti-deadlock (`WiFi.disconnect(true, false)` sebelum `scanNetworks`), watchdog reconnect `25 s`, SoftAP fallback `SUARA-ESP32S3` |
| **Catu Daya** | Tegangan & Arus | USB-C `5V >= 1A` (rail sensor `3.3V` terisolasi), opsi monitor daya `INA219` pada Aux I2C |
| **Enclosure 3D** | Desain Outdoor IP65 | ASA putih reflektif + atap *solar sun-shield*, segel silikon oranye IP65, tiang mikrofon CAD (`Mic_atas.stl` & `Mic_cap.stl`), tersedia versi **Pro RPi4 IP65** dan **Pro Dual Kit (RPi4 + ESP32-S3)** di tab `ABOUT` (`ESP32/web/public/assets/models/*.glb`) |

---

### 10.3 Peta Memori Lengkap & Pengukuran Riil (Static, Runtime, Storage, & Cloud)

| Lapisan Memori | Kapasitas Total | Terpakai (Terukur Riil) | Sisa Bebas (Headroom) | Peruntukan & Detail Teknis |
| :--- | :--- | :--- | :--- | :--- |
| **Program Flash (App Partition)** | `3.145.728 B` (`3.00 MiB` dari `16 MiB` QIO Flash) | **`1.280.527 B` (`40%`)** | **`1.865.201 B` (`60%`)** | Firmware `SUARA_ESP32S3_V7.ino`, DSP IEC 61672, TLS, WebServer lokal, OLED driver. |
| **Static Global DRAM (`.data`/`.bss`)** | `327.680 B` (`320 KiB`) | **`87.868 B` (`26%`)** | **`239.812 B` (`74%`)** | Variabel global statis, state filter biquad, buffer I2S DMA. |
| **Internal SRAM (Runtime Heap)** | `512 KiB` total chip | Saat boot: `~295 KiB`<br>Saat live TLS+Wi-Fi: **`~469 KiB`** | Saat boot: **`216.744 B`**<br>Saat live TLS+Wi-Fi: **`43.584 B` (`42.6 KiB`)** | Menangani Wi-Fi WPA2-Enterprise PEAP, TLS 1.3 handshake/keep-alive, FreeRTOS stack Core 0 & 1, GDMA I2S. |
| **External OPI PSRAM** | `8.388.608 B` (`8.00 MiB`) | **`152.856 B` (`1.8%`)** | **`8.235.752 B` (`7.85 MiB` / `98.2%`)** | Menampung buffer `4096`-titik snapshot FFT, Hann LUT, Welch PSD, & ruang cadangan untuk ekspansi TinyML/CV. |
| **Local Flash LittleFS (Ring 62 Hari)** | `10.354.688 B` (`9.87 MiB` partisi FAT/LittleFS) | **`221.184 B` (`2.14%` — `2.190` record)** | **`10.133.504 B` (`97.86%`)** | Format biner `96 B/menit` + CRC32 (`74.9 hari` fisik; diatur ring otomatis **`62 hari` = `89.280` record = `8.17 MiB`**, cadangan wear-leveling `1.70 MiB`). |
| **NVS Non-Volatile Flash** | `20 KiB` | `< 2 KiB` (`< 10%`) | `> 18 KiB` | Permanen lintas reset/mati listrik: offset kalibrasi FP32, daftar Wi-Fi PSK/EAP, URL cloud. |
| **Cloud Neon PostgreSQL 16 (Aktif)** | `512 MB` (Free Tier Disk) & `5 GB/bln` Egress | **`~20.42 MB` (`3.99%` — `16.960+` baris)** | **`~491.58 MB` (`96.01%`)** | Rata-rata payload efektif setelah split skalar/spektrum `~424 B/baris`, konsumsi egress teroptimasi `98.9%` (`~0.4 GB/bln` untuk 2 jam pantau/hari). |
| **Skala High-Egress (Oracle Always Free)** | `200 GB` Disk, `24 GB` RAM, **`10 TB/bln` Egress** | `0%` (Kit siap migrasi 1-langkah) | `100%` | PostgreSQL 16 + TimescaleDB + PgBouncer (`ESP32/web/infra/oracle-timescaledb/`), kompresi kolumnar ~90%. |

---

### 10.4 Properti DSP Akustik, Persamaan Matematis, & Metrik Output

| Parameter | Simbol / Satuan | Rumus / Spesifikasi Implementasi (`acoustic_dsp.h` & `sonometri_dsp.py`) |
| :--- | :--- | :--- |
| **Tekanan Referensi** | $p_0$ (`20 µPa`) | $0\text{ dB SPL} = 20 \times 10^{-6}\text{ Pa}$ |
| **Equivalent A-Weighted** | $L_{A\text{eq}}$ (`dBA`) | $L_{A\text{eq}} = 10\log_{10}\!\left(\frac{1}{N}\sum_{n=1}^{N}\frac{p_A^2[n]}{p_0^2}\right)$, jendela `1 s` ($N = 48.000$), acuan Kepmen LH 48/1996 (`55 dBA` permukiman, `70 dBA` intens) |
| **Equivalent C-Weighted** | $L_{C\text{eq}}$ (`dBC`) | $L_{C\text{eq}} = 10\log_{10}\!\left(\frac{1}{N}\sum_{n=1}^{N}\frac{p_C^2[n]}{p_0^2}\right)$, menangkap energi bass/mesin berat |
| **Equivalent Z-Weighted** | $L_{Z\text{eq}}$ (`dBZ`) | $L_{Z\text{eq}} = 10\log_{10}\!\left(\frac{1}{N}\sum_{n=1}^{N}\frac{p_Z^2[n]}{p_0^2}\right)$, respons datar `20 Hz – 20 kHz` tanpa pembobotan |
| **Instantaneous C-Peak** | $L_{C\text{peak}}$ (`dBC`) | $L_{C\text{peak}} = 20\log_{10}\!\left(\frac{\max_n |p_C[n]|}{p_0}\right)$, mendeteksi puncak impuls sesaat & indikator overload (`> 120 dBC`) |
| **Time Weighting** | $L_{AF}$ / $L_{AS}$ (`dBA`) | Detektor eksponensial IEC 61672: **Fast `125 ms`** dan **Slow `1.000 ms`** |
| **Dominant Frequency** | $f_{\text{dom}}$ (`Hz`) | $f_{\text{dom}} = \left(k^* + \frac{\ln P_{k^*-1} - \ln P_{k^*+1}}{2(\ln P_{k^*-1} - 2\ln P_{k^*} + \ln P_{k^*+1})}\right)\frac{f_s}{N_{\text{FFT}}}$, $f_s = 48\text{ kHz}$, $N_{\text{FFT}} = 4096$, akurasi `< 0.3 Hz` |
| **Persentil Statistik** | $L_{10}, L_{50}, L_{90}$ (`dBA`) | Distribusi kumulatif energi kebisingan (puncak 10%, median 50%, latar belakang 90%) |
| **Spektrum 1/3-Oktaf & FFT** | `oct31` & `fft96` | 31 pita IEC 61260 (`20 Hz – 20 kHz`) + 96 bin log-frekuensi FFT + 64 titik waveform (`ADC 0–100`, `25 Bit/Div` vertikal, `16 Sample/Div` horizontal) |

---

### 10.5 Properti Backend API, Cache TTL, & Ukuran Payload

| Endpoint (`https://sonometri.vercel.app`) | Metode | Ukuran Payload | Header `Cache-Control` | Fungsi & Konsumen |
| :--- | :--- | :--- | :--- | :--- |
| `/api/ingest` | `POST` | `~0.4 KB` (skalar) / `~1.8 KB` (spektrum 5s) | `no-store` | Penerima paket 1 detik dari ESP32-S3 (`1_esp32s3`) & RPi4 (`2_rpi4`), resolusi Wi-Fi WPS, penulisan Neon PostgreSQL. |
| `/api/history?mode=live` | `GET` | **`~1.8 KB`** | `public, max-age=0, s-maxage=1, stale-while-revalidate=2` | Live tick 1 detik dashboard utama (1 baris skalar + 1 baris spektrum cache L1 4 detik, `{ cache: 'no-store' }` di browser). |
| `/api/history?mode=metrics` | `GET` | **`~4.5 KB`** | `public, max-age=0, s-maxage=1, stale-while-revalidate=2` | Aliran 15–20 paket skalar + statistik storage + lokasi untuk Inspektor Paket Live `/api/metrics`. |
| `/api/history?mode=full&range=...&tz=WIB` | `GET` | **`~18 – 35 KB`** | `public, s-maxage=10, stale-while-revalidate=30` | Grafik tren end-to-end ter-bucket, profil diurnal 24 jam SQL WIB, persentil `L10/L50/L90`, daftar node, dan statistik DB. |
| `/api/metrics` | `GET` | `~23 KB` (HTML) / `~0.8 KB` (Prometheus) | `s-maxage=60` (HTML) / `s-maxage=2` (raw) | Dual-mode: UI **Inspektor Paket Live** di browser & format eksposisi **Prometheus/Grafana** (`?format=prometheus`). |
| `/api/location` | `GET` | **`~0.4 KB`** | `public, s-maxage=30, stale-while-revalidate=120` | Query geo 1-baris super ringan (`queryLatestGeoRowOnly`) untuk peta OpenStreetMap & koordinat GPS/WPS. |
| `/api/export.csv?range=all\|31d\|7d\|24h` | `GET` | Sesuai rentang (`&inline=1` tampil di tab) | Streaming CSV UTF-8 | Ekspor permanen seluruh data atau per node (`&device_id=...`) untuk analisis MATLAB/Python/Excel. |

---

## 11. Log Aktivitas, Flashing, & Verifikasi Produksi — 8 Desember 2026 (07:35 – 12:29 WIB)

Ringkasan lengkap pekerjaan lapangan, perbaikan firmware ESP32-S3, peningkatan UI/UX website, serta snapshot kondisi akhir sebelum perangkat ESP32-S3 dicabut dari `COM10`.

### 11.1 Pembaruan & Flashing Firmware ESP32-S3 (`COM10`, MAC `28:84:85:8c:02:f0`)
- **Build & Flash Produksi (`SUARA_ESP32S3_V7.ino`, `1.280.663 B` = `40%` app flash, `87.868 B` DRAM = `26%`, PSRAM OPI `8 MiB` OK, NVS & LittleFS aman terjaga):**
  1. **Perbaikan Deadlock Scan Reconnect Wi-Fi (`commit 9f3d1d2`)**: Memperbaiki bug `E (39205) wifi:sta is connecting, cannot set config` dengan menambahkan `WiFi.disconnect(true, false)` sebelum `WiFi.scanNetworks()` dan fallback bergantian antara PSK utama & `eduroam`.
  2. **Peningkatan Stabilitas `eduroam` PEAP (`commit 204bb04`)**: Menaikkan TX power dari `15 dBm` → **`19.5 dBm`**, mengaktifkan pemilihan AP terkuat (`WIFI_ALL_CHANNEL_SCAN` + `WIFI_CONNECT_AP_BY_SIGNAL`), dan memperpanjang interval failover `25 s` → **`45 s`** agar autentikasi WPA2-Enterprise PEAP + DHCP tidak terpotong di tengah jalan (mengatasi pemutusan `reason=36` setelah ~1 jam uptime).
- **Verifikasi Hardware & OLED (`125 ms` / `8 FPS`):**
  - Mikrofon `INMP441` OK (`mic_ok=true`, `mic_signal=true`), OLED `SH1106 1.3"` OK (`0x3C`, bar spektrum `22` pita inti `63 Hz – 8 kHz` sementara DSP internal & Web penuh `20 Hz – 20 kHz`).

### 11.2 Peningkatan Website, Backend Live, & Simulator DSP (`https://sonometri.vercel.app/`)
- **`76cfa5a`**: Menghapus kolom *Relative Bar* di tabel persentil `L10/L50/L90`, menambahkan rumus matematis **KaTeX `0.16.11`** pada kartu KPI SLM (`LCeq`, `LZeq`, `Dominant Frequency`, `LCpeak`), serta menambahkan tautan backend langsung.
- **`ffc2e54`**: Menambahkan tombol glowing **`BACKEND LIVE`** di header atas (tampil di semua tab), kartu sorotan **Letak Website Backend Live** di tab `ABOUT`, dan **6 Kartu Slide Horizontal Otomatis Saat Scroll** (*Scroll-Driven Horizontal Cards*) di tab `ABOUT`.
- **`62eb4b8`**: Menambahkan penjelasan **Server Aktif & Referensi Resmi Backend** (Vercel Serverless Node.js 22 + Edge CDN, Neon Serverless PostgreSQL 16, Prometheus OpenMetrics, Oracle Always Free `10 TB/bln`, Azure for Students `$100/thn`, dan `william.md`) di `ABOUT`, `/api/metrics`, dan `william.md`.
- **`9f3d1d2` & `204bb04`**: Meng-upgrade sinkronisasi live web & `/api/metrics` menjadi **1.0 detik** dengan header `Cache-Control: public, max-age=0, s-maxage=1, stale-while-revalidate=2` + `{ cache: 'no-store' }` agar browser tidak pernah menampilkan cache basi.
- **`0b027ca`**: Menambahkan dokumentasi lengkap Bab 10 (latensi end-to-end, properti hardware/DSP, audit memori riil, dan kebijakan cache API) di `william.md` serta panel tabelnya di tab `ABOUT`.
- **`fc9581f`**: Menambahkan pilihan **`LAeq` (Default) / `LCeq` / `LZeq`** pada Hero Meter SLM dengan **highlight persamaan matematis aktif (`RUMUS AKTIF`)**, serta membangun **Simulator Interaktif Alur Sinyal DSP** (*ADC 24-Bit → FFT Domain Frekuensi → Kurva Bobot IEC 61672 A/C/Z → Integrasi LAeq*) lengkap dengan preset (*Kalibrator 1 kHz 94 dB*, *Truk Bass 63 Hz*, *Lalu Lintas*, *Klakson 2.8 kHz*, *Sinkron Sensor Live*) di tab `ABOUT`.
- **`cbe57e4`, `817cf7a`, `7a2e1fe`, `204bb04`**: Poles UI/UX *App vibes* (frosted glass header, hapus subtitle `PostgreSQL Permanen Edge Cached` dan `(Always Active)`, *tabular numerals* anti-goyang, floating glass mobile dock, switcher **22 Bands OLED Default `63 Hz–8 kHz` vs 31 Bands**, label **Live** pada spektrum FFT, hapus jargon `IEC` dari SLM ke `ABOUT`, dropdown simpel 6 tautan backend di `DATA`, toggle garis **`LAeq` (Default) / `LCeq` / `LZeq`** pada Grafik Tren Time Series, dan **0 duplikasi metrik** di tab `SLM`).

### 11.3 Snapshot Kondisi Terakhir Sebelum ESP32-S3 Dicabut (`12:26 WIB`)
- **Status Koneksi**: `online = true`, streaming kontinu 1 detik ke `https://sonometri.vercel.app/api/ingest` (`12:23:50 → 12:23:54 → 12:23:56 WIB`, jarak paket riil `0.80s – 1.28s`).
- **Lokasi Terdeteksi (Wi-Fi WPS)**: `Labtek VIII STEI ITB Ganesha, Bandung`.
- **Database Cloud (Neon PostgreSQL 16)**:
  - **Terpakai**: **`25.70 MiB` (`26.95 MB` / `5.02%` dari `512 MiB`)**, sisa **`~486.3 MiB`** (`94.98%` bebas).
  - **Total Baris**: **`19.992` baris** (`10.815` baris dalam 24 jam terakhir, rata-rata `942 B/baris`, estimasi daya tampung `~50.1 hari` pada laju observasi).
- **Memori ESP32-S3 Live**: `SRAM Bebas = 44.132 B (43.1 KiB)`, `PSRAM Bebas = 8.233.720 B (7.85 MiB)`, `LittleFS Ring 62 Hari = 2.248 record (225.280 B / 2.18%)`.
- **Klarifikasi Opsi Ekspansi Memori/Transfer Backend**:
  - **Neon Free (Aktif Sekarang)**: `512 MB` disk + `5 GB/bulan` transfer (tanpa kartu, $0, sudah hemat egress 98.9%).
  - **Azure for Students (GitHub Student Pack ITB)**: kredit `$100/tahun` tanpa kartu kredit + `100 GB/bulan` transfer gratis (cocok untuk mahasiswa ITB tanpa kartu, terbatas durasi kredit tahunan).
  - **Oracle Cloud Always Free**: `200 GB` disk + `24 GB` RAM + **`10 TB/bulan` transfer gratis selamanya** (bukan `20 TB`; memerlukan verifikasi kartu dan VM Docker dari `ESP32/web/infra/oracle-timescaledb/`).
- **Status Cabut Perangkat**: Seluruh riwayat lokal (`2.248` record LittleFS) dan cloud (`19.992` baris Neon PostgreSQL) sudah tersimpan permanen. **Aman untuk langsung mencabut kabel USB ESP32-S3 sekarang.**

---

## 12. Audit Data Lapangan & Standarisasi IEC 61672 Firmware Lokal — 9 Desember 2026

### 12.1 Audit Forensik Data Uji 9 Desember 2026 (`14:00 – 15:14 WIB`)
- **Penyelamatan Data Asli Tanpa Reset**: Sebelum pembaruan firmware, seluruh data lokal LittleFS (`seq 2251–2403`) dan data cloud 24 jam (`5.976` baris) diekspor mentah ke folder `ESP32/ESP32 testing/audit_20261209/` tanpa mengubah sumber asli.
- **Temuan Utama Jeda Cloud (`07:28:32 → 07:45:17 UTC` / `14:28:32 → 14:45:17 WIB`)**:
  - ESP32 **tetap merekam** agregat 60 detik di LittleFS selama jeda cloud (`seq 2361–2375`).
  - Penjangkaran `epoch_s` (uptime boot sesi S3) menggunakan 4 transisi `seq` eksak di cloud pasca-jeda (`seq 2376–2379`) mengunci waktu boot di **`14:33:35.76 WIB`** (sebaran `0.07 s`, ketidakpastian konservatif `±1.5 s`), dengan validasi silang energi `LAeq 60s` vs Cloud 1 detik berselisih `< 0.15 dB`.
  - Puncak energi selama sesi uji terekam pada `seq 2369` (`14:37:40–14:38:40 WIB`, `LAeq 60s = 92.04 dB`) dan `seq 2370` (`14:38:40–14:39:40 WIB`, **`LAeq 60s = 99.38 dB`**, **`LAFmax = 104.87 dB`**).
  - **Celah yang Teridentifikasi & Diperbaiki**: Versi firmware build `Dec 8 2026` belum menyimpan `dom_hz` (frekuensi dominan) dan waktu UTC/NTP ke dalam record LittleFS 96-byte, sehingga saat Wi-Fi putus frekuensi dominan tidak ikut terekam di flash lokal.

### 12.2 Pembaruan Firmware IEC 61672-1 (`SUARA_ESP32S3_V7`, Flashed `COM10`, Belum `git push`)
1. **Standarisasi Satuan IEC 61672-1 (`dB` Saja, Tanpa `dBA` & Tanpa `LCeq`)**:
   - Mengikuti konvensi resmi **IEC 61672-1** (pembobotan dinyatakan pada simbol besaran `LAeq`, `LAF`, `LAS`, `LAFmax`, `LZeq`, sedangkan satuan selalu **`dB`**, bukan `dBA`/`dBC`/`dBZ`), dan menghapus metrik `LCeq` dari layar OLED maupun antarmuka web lokal ESP32.
2. **Perbaikan Layar OLED 1.3" SH1106 (`oled_display.h`)**:
   - Menambahkan renderer teks presisi piksel (`drawTextPx`) agar tidak bertumpuk dengan garis pemisah.
   - **Halaman 1 (Utama — SLM IEC)**: Header `SONOMETRI` + frekuensi dominan live (`Hz`/`kHz`), angka besar `2×` + satuan besar `2×` **`DB`** (langsung *to the point*, tanpa `DBA` dan tanpa label `LAEQ 1S`), meter batang horizontal `20–120 dB` bertanda skala, baris sekunder **`Z: ...DB  MX: ...DB`** (`LZeq` & `LAFmax`, tanpa `LCeq`), baris persentil **`L10 / L50 / L90`**, dan alamat **IP lokal**.
   - **Halaman 2 (Spektrum & Gelombang)**: Header `...DB` + frekuensi dominan, grafik batang **22 pita 1/3-oktaf (`63 Hz – 8 kHz`)**, dan osiloskop gelombang suara 64 titik.
3. **Penyimpanan Lokal LittleFS + Frekuensi Dominan + Waktu WIB NTP (`storage_31d.h`, `SUARA_ESP32S3_V7.ino`)**:
   - Memanfaatkan 8 byte dari slot `reserved[4]` dalam struct `MeasurementRecord96` (tetap tepat **96 byte** dan **kompatibel mundur 100%** dengan `2.400+` record lama di LittleFS tanpa format!) untuk menyimpan:
     - **`dom_hz`**: frekuensi dominan berbobot energi selama jendela 60 detik (`Hz`).
     - **`dom_hz_peak`**: frekuensi dominan pada detik dengan `LAeq` tertinggi dalam jendela 60 detik (`Hz`).
   - Menambahkan sinkronisasi **SNTP UTC (`configTime`)** otomatis saat Wi-Fi terhubung (`flags` bit 5 = `ntp_ok`), sehingga rekaman lokal langsung menyimpan **epoch UTC riil** dan diformat otomatis menjadi **`waktu_wib` (`YYYY-MM-DD HH:MM:SS`)** saat diekspor (dengan penanda eksplisit `UTC_NTP` vs `UPTIME_S`).
   - Menyederhanakan format ekspor CSV lokal `/api/history.csv` (default 180 baris, dapat diatur hingga `?n=400`, nama file `sonometri_lokal_history.csv`) menjadi kolom bersih:
     `seq,waktu_wib,epoch_s,time_src,laeq_db,lzeq_db,laf_max_db,dom_hz,dom_hz_peak,flags`
4. **Perbaikan Tampilan Web Lokal ESP32 (`web_ui.h`)**:
   - Rebranding menjadi **SONOMETRI — ESP32 S3 Instrumen Akustik IEC 61672**, seluruh satuan **`dB`**, tanpa `LCeq`, indikator status **Waktu NTP WIB**, dan tabel pratinjau lokal LittleFS yang menampilkan langsung `Seq`, `Waktu WIB`, `Sumber Waktu`, `LAeq dB`, `LZeq dB`, `LAF Max dB`, `Dom Freq Hz`, dan `Puncak Freq Hz`.
- **Hasil Kompilasi & Flash (`COM10`)**: `1.285.083 B` (`40%` app flash), `87.932 B` DRAM (`26%`), `Hash of data verified`, partisi LittleFS & NVS tetap utuh. **Perubahan sengaja ditahan lokal (belum di-`git push`) sesuai instruksi.**

---

## 13. Rincian Lengkap Upgrade dari Sistem TA Tahun Lalu (`fe54b7f`) ke SONOMETRI V7

Bagian ini merangkum secara objektif dan dapat diaudit apa saja yang **dipertahankan** dari kode/perangkat grup TA tahun lalu (*baseline* commit [`fe54b7f`](https://github.com/wlmoi/NoiseMonitoring/commit/fe54b7f3ee8627b77874a162027933040d3878c8)) serta apa saja yang **di-refactor dan di-upgrade** hingga menjadi platform **SONOMETRI V7** saat ini.

### 13.1 Referensi Baseline TA Tahun Lalu (*Pure* 0 Baris Berubah di Repositori)
Seluruh arsip asli dari grup TA sebelumnya tetap dipertahankan utuh (tidak dihapus/ditimpa) sebagai rujukan dan pembanding:
- **Commit Baseline**: [`fe54b7f3ee8627b77874a162027933040d3878c8`](https://github.com/wlmoi/NoiseMonitoring/commit/fe54b7f3ee8627b77874a162027933040d3878c8) (*feat: Supply Drop from Previous TA Group*)
- **Folder `Software/`**:
  - [`Software/edge.cpp`](https://github.com/wlmoi/NoiseMonitoring/blob/main/Software/edge.cpp) (`342` baris) — firmware ESP32-S3 *single-core super-loop* yang membaca I2S INMP441 (`48 kHz`, `6000` sampel/`125 ms`) dan mengirim sampel mentah melalui paket USB Serial (`usb_packet_t`) ke PC/Raspberry Pi.
  - [`Software/main.py`](https://github.com/wlmoi/NoiseMonitoring/blob/main/Software/main.py) (`871` baris) — penerima USB Serial & pengolah akustik di sisi PC/Python.
  - [`Software/octave_filter.py`](https://github.com/wlmoi/NoiseMonitoring/blob/main/Software/octave_filter.py) (`75` baris) & [`Software/penjumlahan_log.py`](https://github.com/wlmoi/NoiseMonitoring/blob/main/Software/penjumlahan_log.py) (`53` baris) — filter 1/3-oktaf dan penjumlahan logaritmik awal di Python.
- **Folder `Hardware/`**: `Desain_02_Ver_06.zip`, `box_components.zip`, dan `Dimensi Komponen.xlsx`.

---

### 13.2 Yang Tetap Dipertahankan (Kompatibilitas & Kontinuitas)
1. **Sensor & Laju Cuplik Dasar**: Mikrofon digital MEMS **INMP441** pada `48 kHz` 24-bit melalui I2S (`I2S_NUM_0`).
2. **Skema 31 Pita Sepertiga Oktaf**: Kompatibilitas penuh **31 pita 1/3-oktaf (`20 Hz – 20 kHz`)** (`legacy_31_keys_missing: []` terverifikasi di [`ESP32/evidence/legacy_compatibility_audit.json`](https://github.com/wlmoi/NoiseMonitoring/blob/main/ESP32/evidence/legacy_compatibility_audit.json)).
3. **Geometri Dasar Tiang Mikrofon**: File CAD tiang dan tutup mikrofon awal (`Mic_atas.stl`, `Mic_cap.stl`) tetap dipakai pada desain rumah pelindung terbaru.

---

### 13.3 Tabel Perbandingan Menyeluruh: TA Tahun Lalu vs SONOMETRI V7

| Domain | Baseline TA Tahun Lalu (`Software/` & `Hardware/`) | Upgrade SONOMETRI V7 (`ESP32/arduino/SUARA_ESP32S3_V7/`, `ESP32/web/`, `Rpi4/`) | Lokasi Bukti / Kode di GitHub |
| :--- | :--- | :--- | :--- |
| **1. Arsitektur Komputasi ESP32-S3** | **Single-Core Super-Loop** — ESP32 hanya menjadi *audio streamer* lewat kabel USB Serial (`usb_packet_t`) ke PC/Python; tidak bisa menghitung `LAeq` atau spektrum sendiri. | **Instrumen Mandiri Dual-Core FreeRTOS** — seluruh DSP akustik berjalan langsung di ESP32-S3 tanpa wajib PC: **Core 0 (Priority 4)** menangani I2S GDMA 16-deskriptor (`85,3 ms`, 0% drop) & filter waktu/frekuensi; **Core 1** menangani FFT 4096-point, OLED, Web Server lokal, & Cloud Push. | [`SUARA_ESP32S3_V7.ino`](https://github.com/wlmoi/NoiseMonitoring/blob/main/ESP32/arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino) |
| **2. DSP & Kepatuhan IEC 61672-1** | Pemrosesan di Python dengan 3 cacat terukur: galat sensitivitas peak vs RMS **`-3,0103 dB`**, galat bobot C di `20 kHz` **`8,2486 dB`** (`6,3–20 kHz` melenceng `1,70–8,25 dB`), dan *fake silence band sum* **`14,9136 dB`**. | Filter biquad SOS **IEC 61672-1** pada FPU FP32 (HPF Butterworth orde-4 `14 Hz`, bobot A galat digital maks **`0,0064 dB`**, bobot Z datar `20 Hz – 20 kHz`), detektor **Fast `125 ms`** & **Slow `1.000 ms`**, `LAeq` (1s & sesi), `LZeq`, `LAE/SEL`, `LAFmax/min`, `LApeak`, persentil **`L10/L50/L90/L95`**, dan satuan seragam **`dB`** sesuai IEC 61672-1 (tanpa `dBA`/`LCeq`). | [`acoustic_dsp.h`](https://github.com/wlmoi/NoiseMonitoring/blob/main/ESP32/arduino/SUARA_ESP32S3_V7/acoustic_dsp.h), [`legacy_compatibility_audit.json`](https://github.com/wlmoi/NoiseMonitoring/blob/main/ESP32/evidence/legacy_compatibility_audit.json) |
| **3. Analisis Frekuensi (FFT & 1/3-Oktaf IEC 61260-1)** | Tidak ada FFT di ESP32; filter oktaf hanya berjalan di Python setelah audio diterima via USB. | **4096-point Radix-2 FFT** (`11,71875 Hz/bin`, `20 Hz – 20 kHz`) dengan **Hann Window LUT + Twiddle LUT** (~`5 ms/frame`) + filterbank **IIR multi-rate `6 kHz`** khusus pita rendah `20–63 Hz` (FP64) + **Welch EMA** + **interpolasi parabolik** untuk **`dom_hz`** (`< 0,3 Hz`), `top3`, `fft96` (96 titik log), & `oct31`/`oct22`. | [`acoustic_dsp.h#L22-L620`](https://github.com/wlmoi/NoiseMonitoring/blob/main/ESP32/arduino/SUARA_ESP32S3_V7/acoustic_dsp.h#L22-L620) |
| **4. Antarmuka Layar OLED Lokal** | Tidak ada layar OLED (operasi & kalibrasi mengandalkan tombol fisik `BTN_UP`/`BTN_DOWN` dan serial monitor PC). | **Driver OLED 1.3" SH1106/SSD1306 tanpa dependensi (`8 FPS` / `125 ms`)** dengan 2 halaman bergantian: **Halaman 1** (`LAeq` 2× besar dalam **`dB`**, `dom_hz`, bar meter `20–120 dB`, `LZeq`, `LAFmax`, `L10/L50/L90`, IP aktif) dan **Halaman 2** (spektrum 22 pita `63 Hz – 8 kHz` + gelombang 64 titik). | [`oled_display.h`](https://github.com/wlmoi/NoiseMonitoring/blob/main/ESP32/arduino/SUARA_ESP32S3_V7/oled_display.h) |
| **5. Penyimpanan Lokal & Ketepatan Waktu** | Tidak ada penyimpanan lokal di flash ESP32; jika koneksi USB/PC terputus, data hilang total. | **Ring-buffer LittleFS 62+ hari (`96 byte`/record ber-CRC32 IEEE 802.3)** dengan `seq` monotonik anti-duplikasi, menyimpan **`LAeq`, `LZeq`, `LAFmax`, `dom_hz`, `dom_hz_peak`** secara persisten meski Wi-Fi putus + sinkronisasi **NTP UTC otomatis** yang diekspor langsung ke **`waktu_wib` (`YYYY-MM-DD HH:MM:SS`)** di `/api/history.csv` (`UTC_NTP` vs `UPTIME_S`). | [`storage_31d.h`](https://github.com/wlmoi/NoiseMonitoring/blob/main/ESP32/arduino/SUARA_ESP32S3_V7/storage_31d.h) |
| **6. Web Server Lokal & Kalibrasi NVS** | Tidak ada web server di ESP32. | **Web Dashboard Mandiri tertanam di Flash ESP32 (`http://<IP>/`)**: meter live IEC (`dB`), grafik tren 60 detik, spektrum FFT 4096 & 31 pita oktaf, kalibrator akustik persisten NVS (`94 dB`, `114 dB`, offset manual), tabel pratinjau lokal LittleFS (`Waktu WIB`, `LAeq`, `LZeq`, `LAF Max`, `Dom Freq`), serta unduh CSV lokal 60s & sesi 1s. | [`web_ui.h`](https://github.com/wlmoi/NoiseMonitoring/blob/main/ESP32/arduino/SUARA_ESP32S3_V7/web_ui.h) |
| **7. Konektivitas Wi-Fi & Cloud Permanen** | Hanya USB Serial + GPS UART lokal (`TinyGPS++`). | **Wi-Fi Multi-Priority + `eduroam` WPA2-Enterprise PEAP (`19,5 dBm`, failover 45s)** + **Cloud Backend Vercel Serverless + Neon PostgreSQL 16** (`https://sonometri.vercel.app/`): streaming 1 detik (`/api/ingest`), spektrum 5 detik, lokasi otomatis **Wi-Fi WPS Fingerprint**, peta OpenStreetMap, Inspektor Paket `/api/metrics` + Prometheus, profil diurnal 24 jam WIB, & ekspor CSV permanen. | [`ESP32/web/`](https://github.com/wlmoi/NoiseMonitoring/tree/main/ESP32/web) |
| **8. Multi-Node & Pemodelan Mekanik 3D** | Hanya 1 node ESP32-S3 dan desain casing awal (`Desain_02_Ver_06.zip`). | Dukungan **Multi-Node** (**Node 1 ESP32-S3 `1_esp32s3`** + **Node 2 Raspberry Pi 4 `2_rpi4`** di `Rpi4/`) + **3D Studio WebGL & Casing Minimalis `"SONOMETRI"` 1:1 mm siap 3D Print FDM** (`SONOMETRI_Minimalist_Print_v3/`, dinding `3,00 mm`, dudukan PCB `+0,50 mm`, Powerbank `+0,60 mm`, jalur kabel end-to-end, `ZERO_COLLISION_PASS`). | [`Rpi4/`](https://github.com/wlmoi/NoiseMonitoring/tree/main/Rpi4), [`SONOMETRI_Minimalist_Print_v3/`](https://github.com/wlmoi/NoiseMonitoring/tree/main/SONOMETRI_Minimalist_Print_v3) |

---

### 13.4 Ringkasan Peningkatan Terukur (Audit Kuantitatif)
1. **Akurasi Metrologi Digital**: Galat sensitivitas `-3,01 dB` dan galat bobot frekuensi tinggi hingga `8,25 dB` pada kode tahun lalu telah dieliminasi (`galat bobot A digital = 0,0064 dB`, `bobot C = 0,0022 dB`, konsistensi 31 pita terverifikasi).
2. **Kemandirian Node (*Edge Autonomy*)**: Berubah dari *USB-tethered microphone* menjadi **node SLM otonom** yang tetap merekam >62 hari ke flash internal saat jaringan terputus, kini lengkap dengan **`dom_hz`**, **`dom_hz_peak`**, dan **timestamp WIB NTP**.
3. **Efisiensi Cloud & Skalabilitas**: Skema *multi-tier cache* (Edge CDN + L1 + payload skalar 1s / spektrum 5s) memangkas egress database hingga **~98,9%**, dengan jejak penyimpanan Neon PostgreSQL hanya `~5–6%` dari kuota gratis `512 MiB` untuk ribuan baris produksi.
4. **Verifikasi 0 Konflik Hardware**: Seluruh pemetaan GPIO ESP32-S3-WROOM-1-N16R8 CAM telah diaudit (`0` konflik pin Flash/Octal PSRAM/I2S/I2C/OV5640) di [`ESP32/reports/SUARA_V7_AUDIT_REPORT.md`](https://github.com/wlmoi/NoiseMonitoring/blob/main/ESP32/reports/SUARA_V7_AUDIT_REPORT.md).

---

## 14. Panduan Step-by-Step Arduino IDE (Langsung Play)

Panduan lengkap juga tersedia terpisah di [`ESP32/arduino/README_ARDUINO_IDE.md`](ESP32/arduino/README_ARDUINO_IDE.md). Firmware **0 dependensi library eksternal** — cukup core resmi `esp32` by Espressif Systems v3.x (`3.3.12`).

1. **Tambah URL Board Manager** (`File → Preferences → Additional boards manager URLs`):
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. **Install Core ESP32** (`Tools → Board → Boards Manager`): cari **`esp32`** → install **`esp32 by Espressif Systems` v3.x (`3.3.12`)**.
3. **Buka Sketch**: `ESP32\arduino\SUARA_ESP32S3_V7\SUARA_ESP32S3_V7.ino` *(jangan pindahkan keluar dari foldernya agar 6 file `.h` ikut terbaca)*.
4. **Set Menu `Tools` (WAJIB Persis)**:
   - `Board`: **`ESP32S3 Dev Module`**
   - `USB Mode`: **`Hardware CDC and JTAG`**
   - `USB CDC On Boot`: **`Enabled`**
   - `CPU Frequency`: **`240MHz (WiFi)`**
   - `Flash Mode`: **`QIO 80MHz`**
   - `Flash Size`: **`16MB (128Mb)`**
   - `Partition Scheme`: **`16M Flash (3MB APP/9.9MB FATFS)`**
   - `PSRAM`: **`OPI PSRAM`** *(WAJIB OPI!)*
   - `Upload Speed`: **`921600`** *(atau `460800`)*
   - `Port`: **`COMx`** *(sesuai port ESP32-S3 yang terdeteksi)*
5. **Upload & Langsung Play**:
   - Klik **Upload (`Ctrl+U`)** → tunggu sampai `Hard resetting via RTS pin...`.
   - OLED 1.3" langsung tampil real-time (`DB` IEC 61672-1, `dom_hz`, 22 pita oktaf, gelombang, & IP).
6. **Cek / Atur Wi-Fi via Serial Monitor (`115200 baud`, `Newline`)**:
   - `selftest` (cek mic/OLED/PSRAM/LittleFS), `ip` (cek alamat web lokal `http://<IP>/`), `status`, `csv`.
   - Set Wi-Fi (tersimpan permanen di NVS): `wifi NamaWiFi|Password`, cadangan `wifi_add Backup|Password`, atau Eduroam `wifi_eap eduroam|user@itb.ac.id|password`.
7. **Buka Dashboard**: Lokal di `http://<IP_ESP32>/` (ekspor CSV lokal `/api/history.csv` lengkap dengan `Waktu WIB`, `LAeq`, `LZeq`, `LAFmax`, `dom_hz`, `dom_hz_peak`) & Cloud di `https://sonometri.vercel.app/`.
8. **Jika Port/Upload Bermasalah**: Gunakan kabel USB data; tahan tombol **`BOOT`**, tekan & lepas **`RST`**, lalu lepas **`BOOT`** sebelum klik Upload.


---

## 14. Pembaruan PoC B200 rev. 004, Asal-Usul Filterbank 1/3-Oktaf Time-Domain, & Validasi Live (18 Desember 2026)

Pembaruan ini mendokumentasikan transisi purwarupa kerja (`SONOMETRI_POC`) agar 100% selaras dengan spesifikasi **B200 rev. 004** dan desain **B300 rev. 003** (tanpa kamera/computer vision, tanpa FFT, tanpa `LCeq`/`LCpeak`, dan tanpa tabel persentil `L10/L50/L90`). Daftar terpadu seluruh komponen PoC beserta persamaan dan koefisien filter DSP tersedia pada berkas CSV: [`PoC_Komponen_dan_DSP_SONOMETRI.csv`](PoC_Komponen_dan_DSP_SONOMETRI.csv).

### 14.1 Ringkasan Hardware PoC (`Node-1`, `COM11`)
- **Pemroses Utama**: `ESP32-S3-WROOM-1-N16R8` (Xtensa LX7 2-inti 240 MHz, FPU FP32, SRAM 512 KB, Flash 16 MB partisi `app3M_fat9M_16MB`, OPI PSRAM 8 MB, Wi-Fi STA 15 dBm).
- **Sensor Akustik**: `TDK InvenSense INMP441` MEMS digital I2S (`SCK=GPIO40`, `WS=GPIO41`, `SD=GPIO1`, `VDD=3,3V`, `GND=GND`), 48 kHz, 24-bit signed left-justified dalam slot 32-bit stereo (`BCLK = 3,072 MHz`), *soft slew drive* `GPIO_DRIVE_CAP_0` (`5 mA`) pada `SCK`/`WS`, dan auto-detektor kanal aktif berbasis bit LSB (mengabaikan kanal tri-state mengambang `0x00`/`0xFF`).
- **Tampilan Lokal**: `OLED 1,3 inci SH1106` I2C (`SDA=GPIO47`, `SCL=GPIO21`, `0x3C`) yang diperbarui per **60 detik (1 menit B200)** dengan 2 halaman bergantian tiap 20 detik: Halaman 1 (`LAEQ`, `LZEQ`, frekuensi dominan `F`, jam UTC, `Node-1`, lokasi) dan Halaman 2 (grafik batang 22 pita `63 Hz` sampai `8 kHz` dalam `dBZ`), dilengkapi register **Low-EMI** (`0xD5=0xF0`, `0x81=0x10`, `0xD9=0x22`, `0xDB=0x20`).
- **Acuan Waktu & Cloud**: Klien SNTP UTC internal (`deviasi <= 1 detik`, penutupan interval tepat di batas detik `:00 UTC`), penyimpanan lokal LittleFS (`/sonometri_b200.csv`), serta pengiriman HTTPS POST dengan ACK sinkron ke `https://sonometri.vercel.app` (Vercel Serverless + Neon PostgreSQL `512 MiB`).

### 14.2 Asal-Usul & Penurunan Matematis Filterbank 1/3-Oktaf Time-Domain (Step by Step)

#### A. Mengapa Beralih dari FFT & Python `Software/main.py` ke IIR Multirate Base-2 di ESP32-S3
1. **Kelemahan FFT di frekuensi rendah**: pada `f_s = 48.000 Hz`, FFT 4096 titik hanya memberi resolusi linier `48.000 / 4096 = 11,72 Hz/bin`. Padahal lebar pita 1/3 oktaf pada `63 Hz` hanya sekitar `14,5 Hz` (~1 bin FFT saja), sehingga bentuk tepi pita tidak memenuhi mask filter **IEC 61260-1** dan membutuhkan puluhan KB SRAM.
2. **Kelemahan arsitektur lama `Software/main.py`**: sebelumnya filter oktaf (`scipy.signal.resample_poly` + `butter` orde-6) berjalan di Raspberry Pi dan di-reset setiap 1 detik (tercatat di `Software/sekar.md` menyebabkan galat `-1,5 dB` pada `20 Hz`).
3. **Solusi terpilih di `SONOMETRI_POC` (`oct31_filterbank.h` + `oct31_coeffs_gen.h`)**: **Filterbank IIR Multirate Base-2 Time-Domain kontinu** langsung pada FPU `float32` ESP32-S3 tanpa reset per detik, nol alokasi heap, dan hanya memakai **`1.872 byte` SRAM** untuk seluruh **31 pita (`20 Hz` sampai `20 kHz`)**.

#### B. Konversi I2S 24-bit ke Pascal $p[n]$ dan Struktur Biquad DF2T
1. **Normalisasi & Sensitivitas INMP441** (`acoustic_dsp.h`):
   - Geser 8 bit kanan dari slot 32-bit I2S: $s_{24}[n] = \text{raw}_{32}[n] \gg 8$, lalu normalisasi $x_{\text{norm}}[n] = s_{24}[n] / 2^{23}$ ($2^{23} = 8.388.608$).
   - Acuan tekanan akustik $p_0 = 20\,\mu\text{Pa} \implies 1\text{ Pa RMS} = 20\log_{10}(1 / 20\times 10^{-6}) = 93,98\text{ dB SPL} \approx 94\text{ dB SPL}$.
   - Datasheet INMP441: $-26\text{ dBFS}$ pada $1\text{ Pa RMS} \implies x_{\text{rms},1\text{Pa}} = 10^{-26/20} = 0,050118723\text{ FS} \implies S_{\text{Pa}} = 1 / 0,050118723 = \mathbf{19,95262315\text{ Pa/FS}}$.
   - Dengan faktor kalibrasi lapangan $G_{\text{cal}} = 10^{\Delta L_{\text{cal}}/20}$ (saat ini nominal pabrik $\Delta L_{\text{cal}} = 0,00\text{ dB}$): $p[n] = x_{\text{hp}}[n] \cdot S_{\text{Pa}} \cdot G_{\text{cal}}$.
2. **Struktur Biquad Direct Form II Transposed (DF2T)** untuk setiap SOS $H(z) = \frac{b_0 + b_1 z^{-1} + b_2 z^{-2}}{1 + a_1 z^{-1} + a_2 z^{-2}}$:
   $$y[n] = b_0 x[n] + z_1[n-1], \quad z_1[n] = b_1 x[n] - a_1 y[n] + z_2[n-1], \quad z_2[n] = b_2 x[n] - a_2 y[n]$$
   dilengkapi penjaga *flush-to-zero* ($|v| < 10^{-20} \to 0$) agar tidak terjadi perlambatan *subnormal* IEEE-754 saat ruangan sunyi.

#### C. Filter Pre-Conditioning (HPF) & Pembobotan A (IEC 61672-1:2013)
1. **Jalur Broadband (`LAeq`, `LZeq`)**:
   - **DC Estimator orde-1** ($\alpha = 0,0005 \implies f_c \approx \frac{0,0005 \times 48000}{2\pi} = 3,82\text{ Hz}$).
   - **HPF Butterworth orde-4 pada `14 Hz`** (`hp14_sos_`, 2 biquad, kemiringan `-24 dB/oktaf`, redaman di `20 Hz` hanya `-0,24 dB`) untuk membuang energi infrasonik/angin di bawah `20 Hz` agar `LZeq` akurat.
   - **Pembobotan A IEC 61672-1:2013 Pasal 5.4.6** (`a_sos_`, 4 biquad @ 48 kHz): kutub baku $f_1 = 20,598997$, $f_2 = 107,65265$, $f_3 = 737,86223$, $f_4 = 12194,217\text{ Hz}$ dengan normalisasi $+2,00\text{ dB}$ agar gain tepat `0,00 dB` di `1000 Hz` (galat digital maks `0,0064 dB` dari `20 Hz` sampai `20 kHz`).
2. **Jalur 1/3-Oktaf**:
   - **DC-Blocker / HPF orde-1 pada `2,0 Hz`** (`kDcBlockerSos`: $p = e^{-2\pi(2)/48000} = 0,9997382349$, $b_0 = (1+p)/2 = 0,9998691174$, $b_1 = -b_0$, $a_1 = -p$) agar DC offset MEMS tidak bocor ke pita oktaf rendah (`20 - 63 Hz`).

#### D. Konvensi Exact Base-2 ($G = 2$), Invariansi Koefisien, Anti-Aliasing LPF, & Pita ke-31 (`20 kHz`)
1. **Frekuensi tengah & tepi pita (IEC 61260-1:2014 & ANSI S1.11-2004, Exact Base-2)**:
   $$f_m(x) = 1000 \cdot 2^{x/3}, \qquad f_1 = f_m \cdot 2^{-1/6}, \qquad f_2 = f_m \cdot 2^{+1/6}$$
   Pada skala oktaf paling atas $m = 0$ ($f_{s,0} = 48.000\text{ Hz}$), dirancang 3 filter bandpass orde-6 (3 biquad per filter) untuk $f_{c,0} = \{10079,37;\; 12699,21;\; 16000,00\}\text{ Hz}$.
2. **Bukti pemakaian ulang 1 set koefisien untuk seluruh 10 oktaf ($m = 0\dots 9$)**:
   Saat laju cuplik diturunkan dengan decimasi $\div 2$ sebanyak $m$ tingkat ($f_{s,m} = 48000 / 2^m$), frekuensi ternormalisasi $\hat{f} = f_{c,m} / f_{s,m} = f_{c,0} / 48000$ tetap identik. Maka 1 set koefisien di Flash secara eksak menghasilkan seluruh 30 pita dari `19,69 Hz` ($m=9$, $f_s = 93,75\text{ Hz}$) hingga `16000 Hz` ($m=0$, $f_s = 48\text{ kHz}$), dengan `1000 Hz` tepat pada $m = 4$ ($f_s = 3000\text{ Hz}$) dan `62,5 Hz` pada $m = 8$ ($f_s = 187,5\text{ Hz}$).
3. **Asal-usul Anti-Aliasing LPF (`kDecimLpfSos`, Elliptic orde-8, 4 biquad)**:
   - Batas atas pita `8 kHz` pada tingkat $m = 1$ ($24\text{ kHz}$) adalah $8000 \times 2^{1/6} = 8979,7\text{ Hz}$, sehingga tepi passband dipilih **$f_p = 9,4\text{ kHz}$** (ripple `<= 0,02 dB`).
   - Agar komponen terlipat (*aliasing*) setelah decimasi ke $24\text{ kHz}$ tidak jatuh di bawah $8980\text{ Hz}$, dipilih **$f_{\text{stop}} = 14\text{ kHz}$** (terlipat ke $24 - 14 = 10\text{ kHz} > 8,98\text{ kHz}$) dengan redaman stopband **`>= 85 dB`**.
4. **Penjadwalan decimasi bitwise aman overflow**: lanjut ke oktaf $m+1$ hanya bila `(sample_idx & ((1u << (m + 1u)) - 1u)) == 0`.
5. **Pita ke-31 (`20 kHz`, `kBand20kSos`)**: $f_c = 1000 \cdot 2^{13/3} = 20158,74\text{ Hz}$ ($f_1 = 17959,4\text{ Hz}$, $f_2 = 22627,4\text{ Hz} < 24\text{ kHz}$ Nyquist), dirancang dengan **Butterworth orde-6 (3 biquad)** langsung di $m = 0$ ($48\text{ kHz}$), kutub maks $|p| = 0,939$.
6. **Rincian memori SRAM `Oct31FilterBank<false>`**: `decim_st` (288 B) + `bp_st` (744 B) + `total_sum_sq` (248 B) + `total_count` (248 B) + `slow_energy` (124 B) + `last_valid_db` (124 B) + `has_valid` (31 B) + kontrol & padding (65 B) = **`1.872 byte`** (`< 2 KB`).
7. **Integrasi 60 detik & Metrik**:
   - `LAeq` dan `LZeq` 60 detik dihitung dengan rata-rata energi dari 60 nilai 1-detik: $L_{\text{eq},60\text{s}} = 10\log_{10}\left(\frac{1}{60}\sum_{t=1}^{60} 10^{L_t/10}\right)$.
   - Setiap pita 1/3 oktaf memakai akumulator 2 tingkat (`float32` dalam chunk -> `double64` selama 60 detik) dan dilaporkan **Z-weighted datar (`dBZ`)** sesuai IEC 61260-1. Frekuensi dominan `F` dipilih langsung dari pita tertinggi di antara 22 pita inti (`63 Hz` sampai `8 kHz`).

### 14.3 Hasil Validasi Software, On-Chip ESP32-S3, & Verifikasi Produksi Live
1. **Validasi C++ (`g++ -O3`, sinyal sintetis 24-bit I2S `94,00 dB SPL`)**: **31 / 31 pita (`20 Hz - 20 kHz`) LULUS** dengan galat `-0,02` sampai `-0,16 dB`; *pink noise* 31 pita rata dalam `-0,46` sampai `+0,42 dB`; konservasi energi broadband `+0,05 dB`.
2. **Validasi On-Chip ESP32-S3 (`dspcheck` via `COM11`)**:
   - `62,5 Hz` -> `93,86 dBZ`, `180 Hz` -> `peak 198,4 Hz (92,44 dBZ)`, `1000 Hz` -> `93,94 dBZ`, `2000 Hz` -> `93,95 dBZ`, `8000 Hz` -> `93,97 dBZ`, `20158,7 Hz` -> `93,97 dBZ`.
   - Beban CPU rata-rata: **`786 us / 2.083 us` (`37,7%`)**, `sizeof = 1.872 byte`.
3. **Temuan Hardware PoC Breadboard (Masukan PCB Purwarupa Penuh)**:
   - Uji A/B/A/B di `COM11` membuktikan *charge pump* OLED SH1106 (`~100 Hz`) pada rel `3,3V` bersama INMP441 menaikkan *noise floor* sebesar **`+11,9 dBA`** (`61,0 dBA` OLED ON vs `49,0 dBA` OLED OFF). Mitigasi software memakai register Low-EMI; solusi permanen di PCB final adalah memisahkan jalur catu daya OLED (ke `5V` jika ada LDO onboard) serta memasang filter RC decoupling (`100 Ohm + 10 uF + 100 nF`) pada `VDD-GND` mikrofon dan resistor pull-down `100 kOhm` pada `SD-GND`.
4. **Web Produksi `https://sonometri.vercel.app` (commit `69d78e9`) & Kapasitas Retensi > 2x B200**:
   - Seluruh `43.219` baris lama (`2026-12-03` s.d. `2026-12-18 03:08Z`) telah dicadangkan ke `beforePoC.csv` (`6,92 MB`) sebelum database dibersihkan untuk sesi PoC bersih per `18 Desember 2026`.
   - Terverifikasi live mencatat **`315` menit kontinu** (> 5 jam) pada hari pengujian dengan 5 tombol unduh CSV langsung (`CSV 1 Jam`, `CSV 5 Jam`, `CSV 1 Hari`, `CSV 7 Hari`, `CSV Semua`) yang memuat `laeq_db`, `lzeq_db`, `dom_hz`, dan seluruh **22 kolom pita 1/3 oktaf (`band_63Hz` s.d. `band_8000Hz`)**, tanpa `LCeq`/`LCpeak`/`L10`/`L50`/`L90`.
   - **Retensi > 2x Spesifikasi B200 (target 7 hari; 2x = 14 hari)**:
     - **Lokal LittleFS internal (`~8,5 MiB` efektif @ `~250 B/menit`)**: **`~24,7 hari`** (`~16,5 hari` dengan faktor cadangan `1,5x`); dengan MicroSD `16 GB` sesuai B300 kapasitasnya `> 100 tahun`.
     - **Cloud Neon Postgres (`512 MiB`, bebas `~494 MiB`)**: **`~300 - 450 hari`** untuk 1 node, atau **`~100 - 150 hari`** untuk 3 node simultan.

---

## 15. Rekap Perubahan Master PoC PDF, Data 27 Jam 60/60, Branding TA22, 3D Hardware & Upgrade Halaman About (19 - 20 Desember 2026)

Seluruh perubahan berikut diterapkan langsung pada repositori utama `D:\NoiseMonitoring\NoiseMonitoring` (`origin/main`) dan diterapkan ke produksi web `https://sonometri.vercel.app`.

### 15.1 Bukti Data Live 27 Jam Utuh (60/60 Menit) & Master PoC PDF (`commit f4cfa8d`)
1. **Ekspor CSV 27 Jam Lengkap (`60/60` Menit Valid Berurutan)**:
   - `sonometri_60of60_complete_hours.csv`: **`1.620` baris menit** (27 jam penuh tanpa celah menit, `31` kolom lengkap B200 termasuk 22 pita `63 Hz` sampai `8 kHz` dBZ) dari `2026-12-18 11:00 WIB` sampai `2026-12-19 15:59 WIB`.
   - `sonometri_60of60_rekap_27jam.csv`: rekap rata-rata energi per jam untuk 27 jam lengkap dengan hasil agregat **`LAeq,27h = 71,85 dBA`** dan **`LZeq,27h = 78,51 dBZ`**.
2. **Master Panduan PoC PDF (`Master_Panduan_PoC_SONOMETRI.pdf`, 9 Halaman, 100% Font Tahoma)**:
   - Disusun ulang dari format padat teks menjadi dokumen infografik visual 9 halaman mencakup: B100/B200/B300, perbandingan alternatif FFT 4096 vs Filter Bank IIR Time-Domain (termasuk estimasi memori terburuk Lampiran D.1 dan D.2), penurunan matematis lengkap DSP (konversi I2S 24-bit ke Pascal, HPF 14 Hz, DC-Blocker 2 Hz, bobot A IEC 61672-1, Exact Base-2 $G = 2$, Anti-Aliasing Elliptic LPF orde-8), arsitektur backend/frontend, simulasi Wokwi, dan **Halaman 9** berisi grafik batang serta tabel 27 jam lengkap `60/60`.

### 15.2 Identitas Web `TA22 Noise Monitoring`, Animasi Filter Bank, & Model 3D Prosedural (`commit 7032649`, `b9d68d5`, `6ae8cff`, `9e92666`)
1. **Branding & Logo Teranimasi (`ESP32/web/public/index.html`)**:
   - Nama web diseragamkan menjadi **`TA22 Noise Monitoring`** (tanpa pemisah pipa `|`, tanpa subjudul `STEI ITB Acoustic Station`) lengkap dengan logo animasi 5 batang ekualizer akustik pada navbar, layar pembuka, gerbang login, dan favicon SVG.
2. **Animator Filter Bank 1/3 Oktaf Terkompresi (`20 Hz` sampai `20 kHz`)**:
   - Menyajikan dua kanvas berdampingan secara ringkas: tangga decimator 10 oktaf (`m = 0..9` ke 3 Filter Induk `j = 0, 1, 2` + Band 31 `20 kHz`) dan spektrum 31 pita interaktif lengkap dengan tombol frekuensi cepat (`20 Hz`, `63 Hz`, `180 Hz`, `1 kHz`, `8 kHz`, `20 kHz`, `Pink Noise`, `Live`) serta pemilih bobot `Z` / `A` tanpa pill berlebih.
3. **Model 3D Prosedural `buildTa22Node3D()` yang Jelas & Bebas Ambiguitas**:
   - Dilengkapi menu dropdown rapi (`Model`, `View`, `Mic`), tombol `3D Exploded View`, `Labels`, `Auto Rotate`, `Reset View`, dan 1 tombol `Play` Storytelling dengan interpolasi kamera halus.
   - Komponen internal tergambar tegas dengan tekstur silkscreen terbaca jelas: plat depan **`TA22 NOISE NODE-1`** (menghapus teks salah eja `SONOMETIR`), **`Powerbank 10.000 mAh`** besar di kompartemen belakang, **`Sensor Baterai INA219`**, **`ESP32-S3-WROOM-1-N16R8`** di atas 4 standoff, **`MicroSD 16 GB`**, **`OLED 1.3" SH1106`** live, jalur kabel berwarna, serta **1 titik colokan mikrofon `GX16-5`** tunggal yang mendukung 3 opsi pasang: **Embedded di Alat**, **Colokan Kabel 1 m**, dan **Colokan Kabel 30 m**.

### 15.3 Perbaikan Explode 3D Aksial, Toggle Label ON/OFF, & Upgrade Animasi Kartu About (20 Desember 2026)
1. **Perbaikan 3D Exploded View (`TA22_GRP_EXPLODE` di `ESP32/web/public/index.html`)**:
   - Sebelumnya `applyExplode()` menggeser mesh satu per satu sehingga layar `HW_OLED_Screen` lepas dari bezelnya, mikrofon bergeser menyamping keluar sumbu port `GX16-5`, dan label diam di tempat.
   - Sekarang seluruh komponen dikelompokkan ke dalam **14 sub-rakitan `THREE.Group`** (`TA22_GRP_BASE`, `TA22_GRP_GASKET`, `TA22_GRP_LID`, `TA22_GRP_OLED`, `TA22_GRP_NAMEPLATE`, `TA22_GRP_POWERBANK`, `TA22_GRP_ESP32`, `TA22_GRP_INA219`, `TA22_GRP_MICROSD`, `TA22_GRP_WIRING`, `TA22_GRP_MIC_PORT`, `TA22_Mic_Embedded`, `TA22_MIC_CABLE_1M`, `TA22_MIC_CABLE_30M`) dengan vektor aksial bersih sehingga OLED + bezel tetap menyatu, tutup + 4 baut naik bersamaan, mikrofon terangkat lurus sejajar sumbu `GX16-5`, dan setiap label ikut bergerak menempel pada komponennya.
2. **Tombol Toggle `Labels` Default OFF (`#n3dLabelBtn`), Kontrol Putar Klik-Tahan, & OLED Live 2 Halaman**:
   - Label 3D disetel bawaan **OFF** (`showLabels = false`) agar model tampil bersih saat pertama dibuka, dan dapat dinyalakan kapan saja lewat tombol `Labels`.
   - Interaksi 3D hanya memutar model saat pengguna **klik dan tarik (`pointerdown` + drag)** tanpa menangkap scroll halaman (`enableZoom = false`, `enablePan = false`), serta **langsung mematikan `Auto Rotate`** begitu pengguna memutar model.
   - Layar **OLED 1.3" SH1106** pada model 3D diperbarui langsung dari data live `/api/history?mode=live` (aktif juga di tab About) dan berganti otomatis tiap 4 detik antara Halaman 1 (`NODE-1`, jam WIB, `BATTERY ON`, `F dom`, `LOC`, `LAEQ`, `LZEQ`) dan Halaman 2 (spektrum 22 pita `63HZ OCTAVE BAND 8KHZ`) mengikuti tata letak `oled_display.h`.
   - Menghapus paragraf deskripsi panjang lama (`True 3.0 mm hollow shell... embossed SONOMETRI wordmark`) dan menggantinya dengan deskripsi ringkas satu kalimat.
3. **Pembersihan Subjudul & Tautan Belepotan di Halaman About**:
   - Seluruh subjudul pengganggu pada hero, kartu akordeon, simulator, dan blok backend di tab About disembunyikan; hanya subjudul pada bagian **`Tim Pengembang SONOMETRI STEI ITB`** (`Creators`) yang dipertahankan.
   - Menghapus deretan tautan `.be-spot-links` yang menumpuk (`Raw Grafana Prometheus`, `Live JSON Packet API`, `24h CSV Table Inline`, `Location JSON API`, `Neon DB Console`, `Backend Research (william.md)`).
4. **Empat Interaksi Visual Terukur di Halaman About**:
   - **Before/After Hero (`#baCompareCard`)**: penggeser interaktif (`0 - 100%`) dan 3 tab (`Sebelum`, `Bandingkan`, `Sesudah`) membandingkan artefak nyata **`Software/` tahun lalu** (`ESP32 + RPi4 USB 24 KB/125 ms`, filter bank Python reset tiap 1 detik dengan galat `-1,5 dB` di `20 Hz`, tabel offset pita dengan galat C `8,2 dB` dan offset `0 dB`, pipeline `MQTT + InfluxDB + Grafana`) melawan revisi **B200 rev. 004 aktif** (`1 MCU ESP32-S3 + OLED`, 31 pita IIR kontinu `1.872 B SRAM`, pembobotan IIR time-domain asli, `HTTPS 60 dtk + ACK`, `27 jam 60/60`).
   - **Liquid Distortion Dekoratif (`#ta22LiquidTurb`)**: efek gelombang cairan SVG halus hanya pada latar belakang dekoratif `.about-hero` saat hover, tidak pernah mendistorsi teks, foto, maupun diagram teknis.
   - **Venom Button (`.btn-venom`)**: animasi latar cair saat hover pada tombol CTA utama di About dengan label dan area klik tetap stabil.
   - **Smooth Spiral Gallery Bawaan + Tahan 5 Detik ke Grid (`#hscrollSpiralBtn` / `#hscrollGridBtn`)**: 6 kartu arsitektur sistem selalu tampil dalam mode **Spiral Gallery** yang halus (berbasis delta-waktu `dt`, bebas bentrok transisi CSS `transform`). Menahan klik/sentuhan selama **5 detik** pada area galeri otomatis mengubah tampilan ke mode **Grid** 3 kolom.
5. **Validasi**:
   - Ekstraksi skrip inline `ESP32/web/public/index.html` lolos `node --check` dengan exit code `0`, bebas karakter terlarang, lalu di-commit dan di-push ke `origin/main` untuk auto-deploy Vercel `https://sonometri.vercel.app`.

---

## 16. Rilis Kurasi Final B200, DSP 1-Jalur HPF Orde 5, Optimasi Neon Opsi A, Plug-and-Play GPS/INA219, TinyML Toggle, & Analisis Memori/Termal (23 Desember 2026)

Pembaruan ini mengunci rilis produksi kurasi akhir pada folder [`SONOMETRI/`](SONOMETRI/) (commit `751fd37` di `origin/main`, live pada ESP32-S3 `COM11` / `10.8.109.182` dan `https://sonometri.vercel.app/`). Seluruh dokumentasi teknis, cara validasi SSH, perhitungan memori, estimasi termal, pengkabelan sensor, dan panduan pemrograman end-to-end juga dikemas dalam 1 berkas PDF 8 halaman: [`SONOMETRI/PANDUAN_LENGKAP_SONOMETRI_B200.pdf`](SONOMETRI/PANDUAN_LENGKAP_SONOMETRI_B200.pdf).

### 16.1 Penyederhanaan DSP 1-Jalur, Kalibrasi 2-Layer, & Jendela 96.000 Sampel
1. **HPF Tunggal Orde 5 (`fc = 14,0 Hz`, Toggleable)**:
   - Menghapus redundansi dua HPF sebelumnya (HPF 2 Hz + HPF 14 Hz orde 4) menjadi **1 jalur tunggal HPF Butterworth Orde 5** (`3 SOS`, hardware FPU `float32`) di [`SONOMETRI/SONOMETRI_FINAL/oct31_coeffs_gen.h`](SONOMETRI/SONOMETRI_FINAL/oct31_coeffs_gen.h) dan [`OCT31_IEC61260/gen_oct31_coeffs.py`](OCT31_IEC61260/gen_oct31_coeffs.py).
   - Dapat dinyalakan/dimatikan secara runtime lewat Serial CLI (`hpf5 on` / `hpf5 off`) maupun HTTP (`/api/hpf5?enable=1|0`).
   - Lolos masker penuh **IEC 61260-1:2014 Kelas 1** (`+0,13 dB` margin baik ON maupun OFF), acuan PTB pada `16 Hz` (`-0,96 dB`), `20 Hz` (`-0,07 dB`), serta redaman DC `-199,3 dB`.
2. **Kalibrasi 2-Layer & Sintesis `LZeq`/`LAeq` dari 31 Pita (`calibration_layers.h`)**:
   - Menerapkan `Layer1po = -26,00 dB` (berbasis audit noise floor PoC vs SLM Kelas 1 `Pengukuran 1..7.xlsx`) dan 31 koreksi per pita `Layer2_20Hz` sampai `Layer2_20000Hz` (termasuk penekanan noise 1/f pada `20 Hz` dan `25 Hz`).
   - `LZeq` dan `LAeq` (menerapkan bobot A baku IEC 61672-1 per pita) disintesis langsung dari 31 pita terkalibrasi melalui alur berlabel fungsi (`dspStep1_ScaleToPascal` sampai `dspStep7_ClassifySoundTinyMl`).
3. **Alur Akumulasi Bertingkat & OLED Statis 10 Detik**:
   - **Jendela Live 2 Detik**: `96.000` sampel (`48 kHz`) untuk `LAeq 2s`, `LZeq 2s`, 31 pita, dan frekuensi dominan `F <Hz>Hz` (dBZ datar di seluruh 31 pita `20 Hz` sampai `20000 Hz`, dengan histeresis `1,0 dB`).
   - **Snapshot OLED 10 Detik**: akumulasi energi `5 x 96.000 = 480.000` sampel, diperbarui statis tepat pada detik `:00, :10, :20, :30, :40, :50` dengan sinkronisasi detik UTC (`time(nullptr) != last_oled_sec`, tanpa detik meloncat).
   - **Rekap 60 Detik UTC**: akumulasi `30 x 96.000 = 2.880.000` sampel tepat di batas `:00Z`, disimpan ke LittleFS CSV B200 (`/sonometri_b200_utc_start_60s.csv`) dan dikirim ke cloud.

### 16.2 Optimasi Neon Opsi A (`< 100 MB/Bulan`) & Penutupan 3 Celah Produksi B200
1. **Opsi A Hemat Transfer Neon (`< 2%` Kuota 5 GB/Bulan)**:
   - Firmware menonaktifkan push `live_only` tiap 4 detik (`kEnableCloudLiveOnlyPush = false`) dan hanya mengirim rekap 60 detik UTC (`1.440` POST/hari = `~52 MB/bulan`).
   - Backend [`ESP32/web/api/history.js`](ESP32/web/api/history.js), [`ESP32/web/api/metrics.js`](ESP32/web/api/metrics.js), [`ESP32/web/lib/store.js`](ESP32/web/lib/store.js), dan [`ESP32/web/public/index.html`](ESP32/web/public/index.html) menerapkan Vercel Edge CDN (`s-maxage=15, stale-while-revalidate=30` pada `mode=live/metrics`; `s-maxage=55, stale-while-revalidate=60` pada `mode=full`), polling browser 15 detik / 60 detik yang jeda otomatis saat `document.hidden`, penghapusan query `SELECT` duplikat, penyatuan query spektrum menjadi 1 round-trip SQL, serta cache anchor Wi-Fi 5 menit.
   - Total estimasi transfer Neon turun dari `> 5 GB/bulan` menjadi **`~67 sampai 92 MB/bulan`**.
2. **Idempotensi & Anti-Duplikat Database (`ON CONFLICT DO NOTHING` + ACK)**:
   - Menambahkan index unik `idx_suara_device_recorded_uniq` pada `(device_id, recorded_at)` di Neon PostgreSQL & SQLite serta `ON CONFLICT (device_id, recorded_at) DO NOTHING RETURNING id`.
   - `POST /api/ingest` mengembalikan `{ ok: true, ack: true, inserted, duplicate, stored_at }`; uji replay langsung di produksi terverifikasi mengembalikan `inserted: 0, duplicate: true` tanpa membuat baris ganda.
3. **Status Kelengkapan Jam B200 (`60/60 Menit`)**:
   - `queryDiurnalProfile` menghitung `hourly_valid_mins` (`0..60`) dan `hourly_complete` (`>= 60`), dan dashboard menandai setiap batang jam dengan status eksplisit `B200: Lengkap (60/60 menit)` atau `B200: Tidak lengkap (X/60 menit)`.
4. **Antrean Offline Persisten Flash LittleFS (Tahan Reboot, Pemulihan 30 Menit `< 5 Menit`)**:
   - Setiap rekap 60 detik ditulis ke `/sonometri_cloud_pending.jsonl` di Flash LittleFS (batas `kMaxCloudPendingLines = 180` = **3 jam offline**, tahan mati listrik/reboot) dan baru dihapus setelah menerima ACK `"ok":true` dari server.
   - Saat Wi-Fi tersambung kembali setelah putus 30 menit, 30 paket terkuras lewat TLS Keep-Alive dalam `~15 sampai 30 detik` dan tampil penuh di grafik dashboard dalam `~1,5 sampai 3 menit` (aman di bawah batas 5 menit B200).

### 16.3 Kontrol ON/OFF TinyML (Default OFF) & Plug-and-Play Sensor Baterai/Lokasi
1. **Sakelar ON/OFF TinyML (`kDefaultTinyMlEnabled = false`, Tersimpan di NVS)**:
   - **Mode OFF (Default)**: Step 7 TinyML dilewati total (`0%` beban CPU), dan layar OLED detik `40..59` otomatis menampilkan **`REKAP 60S & STATUS NODE` (`ML:OFF`)** berisi `LA60`, `LZ60`, `F`, `HPF5:ON/OFF`, `TX`, antrean Flash `Q`, dan `RSSI`.
   - **Mode ON**: layar OLED detik `40..59` menampilkan **`KLASIFIKASI SUARA`** (label kelas, `CONF:%`, `F`, `LA`, dan `TINYML`/`DSP-BASE`), kompatibel dengan panduan [`SONOMETRI_POC/TINYML_INTEGRATION_CONSTRAINT_PROMPT.md`](SONOMETRI_POC/TINYML_INTEGRATION_CONSTRAINT_PROMPT.md).
   - Dapat diubah melalui 4 cara: tombol fisik onboard **`BOOT (GPIO0)`**, tombol Web UI di `/` dan `/sonometri`, HTTP API `/api/tinyml?enable=1|0|toggle=1`, atau Serial CLI `tinyml on/off/toggle`.
2. **Sensor Estimasi Baterai Plug-and-Play (`INA219`, `I2C 0x40`, `SDA=GPIO47`, `SCL=GPIO21`)**:
   - `kIna219MeasuresBattery = true` dengan auto-probe saat boot dan hot-probe otomatis tiap 5 detik. Begitu terpasang, firmware menghitung estimasi persentase Li-Ion 1S (`3,30..4,20 V`) atau 2S (`6,60..8,40 V`), menampilkan `BAT:x.xxV yy%` di OLED detik `20..39`, serta mengisi kolom tegangan CSV dan `/api/status`. Saat dilepas, otomatis kembali menampilkan `BATTERY --` dan kolom CSV kosong `""`.
3. **Sensor Estimasi Lokasi Plug-and-Play (`GPS u-blox NEO-6M/M8N`, `UART1 9600`, `RX=GPIO14`, `TX=GPIO2`)**:
   - Parser NMEA `$GxGGA`/`$GxRMC` non-blocking dengan verifikasi checksum (`pollUbloxGps()`) aktif bawaan tanpa library tambahan. Begitu mendapat fix satelit, koordinat otomatis tampil di OLED (`LOC:lat,lon`), tersimpan di CSV, terkirim ke peta cloud (`geo_source: "GPS u-blox Hardware"`), dan terpantau via CLI `gps` serta `/api/status`.

### 16.4 Ringkasan Perhitungan Memori (`96.000` Sampel Streaming) & Estimasi Termal (`1,5x`)
1. **Memori Terukur Live (`SONOMETRI_FINAL`, `COM11`)**:
   - **Program Flash (`app0`)**: `1.315.438 B` (**41%** dari `3,00 MB`; sisa `1,76 MB` untuk model TinyML).
   - **SRAM**: statis global `90.316 B` (**27%** dari `320 KiB`), heap runtime bebas `~132,8 KiB` (saat Wi-Fi + TLS + WebServer + OLED + DSP aktif).
   - **PSRAM OPI**: bebas `7,98 MB` (**99,8%** bebas dari `8,00 MB`).
   - **Efisiensi Streaming `96.000` Sampel**: blok `mono_buf[1000]` (`4.000 B`) dipakai ulang 96x (hemat ~90% dibanding `375 KiB` buffer mentah). Total jalur sampling + DSP + akumulasi 2s/10s/60s + stack audio/cloud hanya **`~62,3 KiB`** SRAM (`GDMA 32 KiB + dma_stereo 4 KiB + mono_buf 4 KiB + state/akumulator ~5 KiB + stack 16 KiB`).
   - **Penyimpanan**: LittleFS bebas `9,12 MB` (CSV B200 `~260 B/menit` = `0,36 MB/hari`, tahan **~25 hari**; antrean 30 menit = `36 KB`; batas 180 menit = `216 KB`). Neon DB bebas `502,4 MB` (`~1.072 B/baris` = `1,54 MB/hari`, tahan **~11 bulan nonstop**).
2. **Estimasi Pemanasan (Heating) & Daya 24 Jam (Safety Factor `1,5x`)**:
   - Disipasi PCB nominal `~0,75 sampai 0,80 W` -> desain `1,5x` = **`1,20 W`** dengan LDO standar (`~0,89 W` bila memakai Buck DC-DC 85%).
   - Kenaikan suhu box konveksi alami (`10 C/W`) pada `1,5x`: $\Delta T_{\text{box}} = +12,0^\circ\text{C}$. Estimasi suhu chip ESP32-S3 (`1,5x`): meja lab `46,5 C`, box indoor `57 C`, box outdoor terik `73 C` (tetap di bawah batas operasi chip & INMP441 `85 C`; untuk outdoor wajib casing PETG/ABS/ASA warna putih + solar shield serta pemisahan baterai Li-Ion agar pengisian `<= 45 C`).
   - Kebutuhan energi mandiri 24 jam pada margin `1,5x`: $E_{24\text{h}} = 28,8\text{ Wh}$ (setara baterai 3,7 V minimal **`10.000 mAh`** pada efisiensi ~82%).

### 16.5 Kurasi Repositori Folder `SONOMETRI/`
- Seluruh build lama di `SONOMETRI/` dan 15 folder `build_candidate_*` di `SONOMETRI_POC/` telah dipindahkan ke `_archive_legacy_builds/` (diabaikan di `.gitignore`).
- Folder [`SONOMETRI/`](SONOMETRI/) di GitHub kini hanya berisi 3 komponen rilis bersih siap pakai:
  1. [`SONOMETRI/SONOMETRI_FINAL/`](SONOMETRI/SONOMETRI_FINAL/) (14 berkas `.ino` & `.h` siap langsung dibuka di Arduino IDE 2.x atau diunggah lewat `arduino-cli`).
  2. [`SONOMETRI/PANDUAN_LENGKAP_SONOMETRI_B200.pdf`](SONOMETRI/PANDUAN_LENGKAP_SONOMETRI_B200.pdf) (panduan 8 halaman mencakup SSH, DSP, memori, termal 1,5x, TinyML, pengkabelan INMP441/u-blox/INA219, dan langkah program end-to-end).
  3. [`SONOMETRI/README.md`](SONOMETRI/README.md) (ringkasan cepat build & upload).


---

## 17. Finalisasi Produksi 3-Node SONOMETRI, Konsep C OLED, Mitigasi EMI 315 Hz, & Koreksi Sinkronisasi Frekuensi Dominan (30 - 31 Desember 2026)

Pembaruan akhir ini menyatukan seluruh hasil uji lapangan pada **Node-1 (`COM11`)** dan **Node-2 (`COM13`)** menuju rilis siap pakai **3 Node** (`Node-1`, `Node-2`, `Node-3`) dengan firmware tunggal [`SONOMETRI/SONOMETRI_FINAL/`](SONOMETRI/SONOMETRI_FINAL/), panduan end-to-end Arduino IDE & VS Code di [`SONOMETRI/howto.md`](SONOMETRI/howto.md), serta dashboard produksi `https://sonometri.vercel.app`.

### 17.1 Pipeline DSP Final (`96.000` Sampel / 2 Detik), HPF5 Default OFF, & Pemisahan Kalibrasi vs Equalizer
1. **Akuisisi 2 Detik (`96.000` sampel @ `48 kHz`)**: Setiap jendela filterbank 1/3-oktaf 31 pita (`20 Hz - 20 kHz`) mengintegrasikan tepat `96.000` sampel (`5` jendela = `10 s` untuk OLED, `30` jendela = `60 s` untuk CSV lokal & Cloud).
2. **HPF Orde-5 (`14 Hz`) Default OFF (`kEnableHpfOrder5 = false`)**: Hasil uji A/B live pada Node-1 menunjukkan selisih `<= 0,15 dB` di ruang lab (`HPF ON`: `LAeq 48,38 dBA`, `LZeq 51,36 dBZ`; `HPF OFF`: `LAeq 48,23 dBA`, `LZeq 51,25 dBZ`). HPF5 dinonaktifkan sebagai bawaan agar respons rendah `12,5 - 20 Hz` terbuka penuh, namun tetap dapat diaktifkan sewaktu-waktu via HTTP `/api/hpf5?enable=1` atau CLI `hpf5 on`.
3. **Pemisahan Jelas Layer 1 (Kalibrasi Sensitivitas) & Layer 2 (Equalizer per Pita)**:
   - **Layer 1 (`Layer1po = -25.58 dB`)**: satu angka kalibrasi sensitivitas global di seluruh 31 pita.
   - **Layer 2 (`Layer2_20Hz .. Layer2_20000Hz`)**: koreksi respons frekuensi spesifik tiap pita (termasuk `Layer2_315Hz = +0.20 dB`) dipertahankan murni tanpa distorsi multiplikatif agar akurasi sinyal keras (`60 - 100 dB`) tetap terjaga (`error <= 0,04 dB` di `60 dB` dan `0,00 dB` di `80 dB`).

### 17.2 Audit A/B & Mitigasi EMI OLED pada Pita `315 Hz`
1. **Pembuktian Akar Masalah (Uji A/B Live Hardware Node-1)**:
   - Verifikasi respons filterbank IIR pada `314,98 Hz` terbukti datar (`-0,061 dB`).
   - Uji A/B **OLED ON vs OLED OFF** membuktikan bahwa saat daya *charge-pump* OLED SH1106 dimatikan, level pita `315 Hz` turun dari `31,0 - 42,7 dB` menjadi **`23,0 dB`** (sejajar dengan `250 Hz = 22,4 dB`) dan `LAeq` turun `6,02 dB` (`52,04 -> 46,02 dBA`). Penyebabnya adalah riak arus *charge-pump* OLED pada rel `3,3V` bersama INMP441 (`PSRR -75 dBFS`).
2. **Mitigasi Firmware (Aktif di `SONOMETRI_FINAL`)**:
   - **OLED Low-EMI** ([`oled_display.h`](SONOMETRI/SONOMETRI_FINAL/oled_display.h)): kontras diturunkan ke `0x81, 0x06` dan header halaman `40-59s` diganti dari blok putih penuh (`fillRect`) menjadi garis tipis (`drawHLine` + teks normal) untuk menekan lonjakan arus *charge-pump* sekitar `~70%`.
   - **Pengurangan Daya Linear Noise Floor EMI (`calSubtractOled315HzEmi`)** ([`calibration_layers.h`](SONOMETRI/SONOMETRI_FINAL/calibration_layers.h)): mengurangkan daya linear noise floor EMI (`kOled315HzEmiFloorDb = 39.50 dB`) khusus saat OLED aktif dan mode simulasi mati, dijepit ke rata-rata daya tetangga `250 Hz` & `400 Hz` agar tidak pernah memotong sinyal akustik asli.
3. **Hasil Verifikasi Live A/B (Node-1)**:
   - **Pink Noise**: `250 Hz = 38,45 dB`, **`315 Hz = 39,21 dB`** (live `38,1 dB`, selisih hanya `+0,76 dB`), `400 Hz = 36,64 dB`, `LAeq 60s = 58,61 dBA`, `LZeq 60s = 58,72 dBZ`, status **`BROADBAND`** (nol false positive `TONAL 315 HZ`).
   - **Nada Murni `300 Hz`**: **`315 Hz = 47,9 dB`** (`+12,6 dB` di atas `250 Hz` dan `+12,9 dB` di atas `400 Hz`), `DOM_HZ = 315,0 Hz`, status **`TONAL 315 HZ`** & **`STEADY`**.
4. **Rekomendasi Hardware PCB Final**: Gunakan jalur *star-power* terpisah untuk OLED serta filter RC decoupling **`100 - 220 Ohm` + `47 - 100 uF`** pada pin `VDD` INMP441 (jangan `1 kOhm` karena jatuh tegangan `1,4 V` pada arus `1,4 mA` berisiko *brownout*).

### 17.3 Penelusuran & Koreksi Sinkronisasi Frekuensi Dominan (`F`)
Ditemukan 4 penyebab mengapa `F` terasa tertinggal dibanding `LAeq` dan `LZeq`, seluruhnya telah diperbaiki di [`SONOMETRI_FINAL.ino`](SONOMETRI/SONOMETRI_FINAL/SONOMETRI_FINAL.ino):
1. **Efek "Bayangan Energi" 10 Detik pada `g_oled_10s.dominant_hz`**: Sebelumnya `newOled10s.dominant_hz` mengambil `argmax(oct10s)` (rata-rata daya linear 10 detik). Saat nada berganti di tengah jendela 10 detik (misal dari Pink Noise `59 dB` ke `300 Hz` `49 dB`), `LAeq` dan `LZeq` langsung bergeser pada detik `:10` berikutnya, tetapi `oct10s` masih didominasi bayangan energi nada lama selama 10 detik tambahan. **Koreksi**: `newOled10s.dominant_hz` kini memakai **`win_dom_hz`** (strict `argmax` dari jendela 2 detik `96.000` sampel terbaru tepat pada batas `:00, :10, :20, :30, :40, :50`) sehingga `F` langsung berubah serentak bersama `LAeq` dan `LZeq`.
2. **Hysteresis Sticky `+1,0 dB` pada `win_dom_hz`**: Logika lama `if (bestDbZ < prevDbZ + 1.0f) bestBand = prev_dom_band` menahan frekuensi lama walaupun pita baru sudah lebih besar. **Koreksi**: hysteresis dihapus total sehingga `win_dom_hz` murni memilih pita tertinggi dari 31 pita (`20 Hz - 20 kHz`).
3. **Glitch Penimpaan Sesaat di Batas 60 Detik**: Sebelumnya blok mutex terpisah sempat menimpa `g_live_dom_hz` dan `g_live_oct31` dengan rekap 60 detik sebelum ditimpa balik oleh data live 2 detik. **Koreksi**: seluruh state live (`g_latest_ac`, `g_oled_10s`, `g_live_dom_hz`, `g_live_oct31`, `g_live_top3_hz`, `g_live_top3_db`, `g_live_octave_seq`) diperbarui secara atomik dalam satu kunci mutex tunggal.
4. **Kartu Top-3 Web Lokal (`web_ui.h`) & Status 10s**: `g_live_top3_hz` & `g_live_top3_db` kini langsung diisi dari 3 pita terbesar `win_octave_db` setiap 2 detik (sebelumnya `0 Hz` karena `spectrumTask` dinonaktifkan), dan field `dom_hz` ditambahkan ke objek `live_10s` pada `/api/sonometri/status`.

### 17.4 UI OLED 3-Halaman Final (Konsep C), CSV Excel-Native, & Audit Bug End-to-End
1. **Sinkronisasi OLED 10 Detik (`:00, :10, :20, :30, :40, :50`) & Fase `HARDWARE STARTUP`**:
   - **Startup tunggal**: `HARDWARE STARTUP` -> `SYNCING UTC...` -> `START :00 (XXS)`.
   - **00 - 19s (Octave Band)**: Skala linear eksak **`25, 40, 55, 70, 85, 100 dB`** (`+15 dB = 9 px`, `3 px` per `5 dB`, nol angka terlewat), garis bantu putus-putus, label `DB` di kiri atas dan `HZ` di ujung kanan sumbu X (`63, 250, 1K, 4K, 8K`).
   - **20 - 39s (SLM Utama)**: Ukuran font `drawText2x` seragam untuk `LAEQ` dan `LZEQ`, dilengkapi `BAT`, `LOC`, dan `F`.
   - **40 - 59s (Konsep C Zero-Heat Acoustic Physics Profiler)**: Header simetris `FREQ: <STATUS>` dan `TIME: <STATUS>` dengan nilai rata kanan eksplisit (`LZEQ - LAEQ`, `TONE - NBR` atau `DOM FREQ`, `L10 - L90`, `LAFMAX - LAEQ`) tanpa tanda em-dash/angka misterius.
2. **CSV 31-Pita Excel-Native & Bug Fix End-to-End**:
   - Format `timestamp_utc` diubah ke **`YYYY-MM-DD HH:MM:00`** (langsung terbaca sebagai DateTime asli di Excel; JSON API tetap ISO-8601 `T...Z` untuk PostgreSQL `TIMESTAMPTZ`) pada 46 kolom lokal ([`sonometri_minute.h`](SONOMETRI/SONOMETRI_FINAL/sonometri_minute.h)) dan 47 kolom cloud ([`ESP32/web/lib/store.js`](ESP32/web/lib/store.js)), mencakup seluruh 31 pita `20 Hz - 20000 Hz`.
   - Perbaikan bug `fmtHz` di [`ESP32/web/public/index.html`](ESP32/web/public/index.html) (`10 kHz` dan `20 kHz` sebelumnya terpotong menjadi `1 kHz` / `2 kHz`, sudah dideploy `READY` ke Vercel), proteksi histogram startup `L90` (`laf_db > -60 dB`), auto-rotasi LittleFS di kapasitas `88%`, komentar `[FLOWCHART 0..3]` di `SONOMETRI_FINAL.ino`, serta mode flash cepat `-FlashOnly` (~15 detik) di [`SONOMETRI/upload_sonometri.ps1`](SONOMETRI/upload_sonometri.ps1) dan panduan 3-node lengkap di [`SONOMETRI/howto.md`](SONOMETRI/howto.md).


---

## 18. Audit Design Choices SONOMETRI_FINAL (Alasan di Balik Setiap Keputusan Desain)

**Tanggal audit:** 1 Januari 2027, 08:25 WIB (01:25 UTC)
**Diaudit terhadap:** commit `3131f54` (`origin/main`), firmware yang sedang berjalan di **Node-1 (`COM11`, MAC `28:84:85:8c:02:f0`)** dan **Node-2 (`COM13`, MAC `28:84:85:65:5c:0c`, di-flash 31 Desember 2026 23:59 WIB)**, serta produksi web `https://sonometri.vercel.app` (deployment `sonometri-6u2xfcrur`, Ready).
**Metode:** pembacaan langsung konstanta di kode (`calibration_layers.h`, `acoustic_dsp.h`, `oled_display.h`, `SONOMETRI_FINAL.ino`, `ESP32/web/lib/store.js`, `ESP32/web/api/history.js`) + data uji live A/B pada 30 sampai 31 Desember 2026.

Format tiap baris: **Keputusan** -> **Alasan** -> **Alternatif yang ditolak** -> **Bukti / lokasi kode**.

### 18.1 Akuisisi & DSP

| # | Keputusan | Alasan | Alternatif yang Ditolak | Bukti / Lokasi |
| :-- | :-- | :-- | :-- | :-- |
| 1 | **Sampling 48 kHz, 24-bit I2S (INMP441)** | Nyquist 24 kHz menutup pita `20 kHz` (tepi atas `22,6 kHz`). 24-bit memberi rentang dinamik digital jauh di atas SNR mikrofon (`61 dBA`). | 44,1 kHz (tepi pita `20 kHz` terlalu mepet Nyquist). | `suara_dsp::kSampleRateHz` |
| 2 | **Jendela integrasi 2 detik = `96.000` sampel** | Pita terendah (`20 Hz`, lebar `~4,6 Hz`) butuh waktu integrasi panjang agar varians statistik kecil. 2 s juga membagi 10 s (OLED) dan 60 s (CSV) secara eksak (5 dan 30 jendela). | 1 s (varians pita rendah lebih besar), 125 ms (hanya cocok untuk detektor Fast). | `kLiveWindowSec = 2u`, `kWindowsPer10s = 5`, `kWindowsPerMinute = 30` |
| 3 | **Filter bank IIR time-domain multirate Base-2, bukan FFT** | FFT 4096 di 48 kHz hanya `11,72 Hz/bin`, padahal pita `63 Hz` lebarnya `~14,5 Hz` (1 bin), sehingga tidak bisa memenuhi mask IEC 61260-1. IIR multirate memakai 1 set koefisien untuk 10 oktaf (frekuensi ternormalisasi identik setelah desimasi ÷2), cuma `1.872 B` SRAM, dan kontinu tanpa reset. | FFT 4096 (resolusi rendah, `~48 KiB` SRAM); filter Python di Raspberry Pi dengan reset per detik (galat `-1,5 dB` di `20 Hz`). | `oct31_filterbank.h`, Bab 14.2 |
| 4 | **Float32 di filter, double64 di akumulator energi** | ESP32-S3 punya FPU hardware float32 (1 siklus FMA). Akumulasi energi berjam-jam butuh mantissa 53-bit agar tidak drift. | Full double64 (emulasi software, `~15x` lebih lambat, CPU naik, chip lebih panas). | `commitChunk()` memakai `double total_sum_sq` |
| 5 | **HPF orde-5 14 Hz default OFF (`kEnableHpfOrder5 = false`)** | Uji A/B live Node-1: selisih `<= 0,15 dB` di lab. Mematikannya membuka respons `12,5 - 20 Hz` dan hemat 3 biquad per sampel. INMP441 sendiri sudah punya HPF internal di sekitar `~10 Hz`. Masih bisa dinyalakan via `/api/hpf5?enable=1` atau CLI `hpf5 on` untuk lokasi berangin. | Selalu ON (memotong data infrasonik yang diminta). | `calibration_layers.h:39` |
| 6 | **Kalibrasi setelah filter bank, bukan sebelumnya** | Sinyal dibiarkan di skala penuh saat melewati biquad, sehingga dynamic range di dalam filter tetap maksimal. Karena sistemnya linear, mengalikan gain sebelum atau sesudah filter secara matematis sama, tapi sesudah filter lebih aman dari sisi presisi angka. | Kalibrasi di depan filter (secara matematis setara, presisi numerik sedikit lebih buruk). | `dspStep4_ApplyCalibrationLayers()` |
| 7 | **Kalibrasi 2 lapis terpisah: Layer 1 (sensitivitas, 1 angka) & Layer 2 (equalizer, 1 angka per pita)** | Dua pertanyaan berbeda: "berapa angka digital untuk 1 Pa?" (berubah kalau alat bergeser, dicek pakai kalibrator 94 dB) vs "di frekuensi mana mikrofon terlalu peka atau kurang peka?" (relatif tetap per jenis mikrofon + casing). Memisahkan keduanya membuat kalibrasi ulang lapangan cukup mengubah 1 angka. | 1 tabel gabungan 31 angka (kalibrasi ulang harus mengubah 31 angka). | `Layer1po = -25.58f`, `Layer2_*` di `calibration_layers.h` |
| 8 | **Layer 1 berupa pengurangan dB (`-25,58 dB`), bukan penguat** | Dalam dB, menambah atau mengurangi = mengalikan gain linear (`10^(-25,58/20) = 0,0526x`). Angkanya negatif karena sinyal digital mentah lebih besar daripada tekanan Pascal sebenarnya setelah konversi sensitivitas nominal. | Tidak ada; ini hanya cara penulisan. | `updateCalGain()` |

### 18.2 Mitigasi EMI 315 Hz

| # | Keputusan | Alasan | Alternatif yang Ditolak | Bukti / Lokasi |
| :-- | :-- | :-- | :-- | :-- |
| 9 | **`Layer2_315Hz` tetap `+0,20 dB` (jujur)** | Filter di `314,98 Hz` terbukti datar (`-0,061 dB`). Masalahnya bukan respons mikrofon, tapi derau listrik dari OLED. | Menurunkan `Layer2_315Hz` ke `-10 dB` (ditolak: sinyal asli `60 - 100 dB` di 315 Hz ikut turun 10 dB, akurasi kelas 1 rusak). | `calibration_layers.h:58` |
| 10 | **Pengurangan daya linear noise floor (`kOled315HzEmiFloorDb = 39,50 dB`), dijepit ke rata-rata 250 & 400 Hz** | Derau EMI bersifat aditif (menjumlah daya), jadi cara benar menghilangkannya adalah mengurangi daya, bukan mengali gain. Dijepit ke tetangga supaya tidak pernah lebih rendah dari lantai alami. Galat di sinyal asli: `<= 0,04 dB` di 60 dB, `0,00 dB` di 80 dB. Hanya aktif saat OLED ON dan mode simulasi OFF. | Gain negatif (rusak di sinyal keras); mematikan OLED total (kehilangan display). | `calSubtractOled315HzEmi()`; bukti A/B: OLED OFF -> 315 Hz turun dari `31 - 42,7 dB` ke `23,0 dB`, LAeq turun `6,02 dB` |
| 11 | **OLED low-EMI: kontras `0x06`, header garis tipis (bukan blok putih)** | Arus charge-pump SH1106 sebanding dengan jumlah piksel menyala. Blok putih penuh = lonjakan arus = riak di rel 3,3 V yang dibagi dengan INMP441. | Kontras default `0x7F` dan banner terbalik (riak lebih tinggi `~70%`). | `oled_display.h` init `0x81, 0x06`, `drawHLine` |
| 12 | **Solusi permanen di PCB: star-power + RC `100 - 220 Ohm` & `47 - 100 uF`** | Software hanya meredam; sumber derau harus diputus di hardware. | `1 kOhm + 1 uF` (ditolak: jatuh tegangan `~1,4 V` di arus `1,4 mA`, INMP441 bisa brownout di bawah `1,8 V`). | Bab 17.2 |

### 18.3 Frekuensi Dominan & Karakteristik (Konsep C)

| # | Keputusan | Alasan | Alternatif yang Ditolak | Bukti / Lokasi |
| :-- | :-- | :-- | :-- | :-- |
| 13 | **`F` = argmax murni 31 pita, tanpa hysteresis** | Pengguna melihat `F` telat dibanding LAeq/LZeq. Hysteresis `+1 dB` menahan pita lama. | Hysteresis `+1 dB` (dihapus 31 Des 2026). | `win_dom_hz` di `audioDspTask` |
| 14 | **`F` di OLED 10 s memakai jendela 2 s terbaru, bukan rata-rata 10 s** | Rata-rata daya 10 s menyimpan "bayangan" nada lama yang lebih keras sampai 10 s. LAeq/LZeq tetap rata-rata 10 s (memang definisinya Leq), tapi `F` adalah "apa yang dominan sekarang". CSV 60 s tetap memakai argmax dari rata-rata 60 s agar konsisten dengan kolom pita di baris yang sama. | argmax rata-rata 10 s (telat sampai 10 s). | `newOled10s.dominant_hz = win_dom_hz` |
| 15 | **Konsep C "Zero-Heat Profiler" di halaman 40 - 59 s, TinyML default OFF** | Semua indikator (`LZeq - LAeq`, `TONE - NBR`, `L10 - L90`, `LAFmax - LAeq`) dihitung dari data yang sudah ada, jadi beban CPU tambahan `~0%` dan ESP32 tidak makin panas. TinyML tetap bisa dinyalakan via tombol BOOT / web / CLI. | TinyML selalu ON (beban CPU + panas, belum ada model terlatih final). | `computeAcousticCharProfile()`, `kDefaultTinyMlEnabled` |
| 16 | **Histogram L10/L90 mengabaikan `LAF <= -60 dB`** | Sampel nol saat startup masuk bin 0 dan membuat `L10 - L90 = 45 dB` palsu di menit pertama. | Tanpa guard (bug menit pertama). | `acoustic_dsp.h` guard `laf_db > -60.0f` |

### 18.4 Waktu, Tampilan, & Arsitektur Task

| # | Keputusan | Alasan | Alternatif yang Ditolak | Bukti / Lokasi |
| :-- | :-- | :-- | :-- | :-- |
| 17 | **Rekap menit ditutup tepat di `:00 UTC` (SNTP)** | 3 node dan cloud harus bisa dibandingkan baris-per-baris di timestamp yang sama. | Interval berbasis uptime (tiap node geser sendiri). | `sonometri_poc::nextMinute()` |
| 18 | **OLED update tiap 10 s di `:00, :10, :20...`, 3 halaman per 20 s** | Angka statis 10 s lebih mudah dibaca manusia daripada angka yang berubah tiap detik, dan semua halaman membaca snapshot yang sama sehingga tidak ada angka yang saling bertentangan. | Refresh 8 FPS (angka loncat-loncat, arus OLED lebih tinggi). | `g_oled_10s`, `refreshOledDisplay()` |
| 19 | **Skala grafik OLED linear `25, 40, 55, 70, 85, 100 dB` (`+15 dB = 9 px`)** | Tidak ada angka yang terlewat, jarak antar garis sama, batas 55 & 70 dB (Kepmen LH 48/1996) tepat jatuh di garis bantu. | `0 - 95 dB` (batang kecil, tidak kelihatan bergerak di ruangan tenang). | `oled_display.h` |
| 20 | **Audio di Core 1 prioritas 6, cloud di Core 0 prioritas 1** | Wi-Fi stack ESP32 berjalan di Core 0. Memisahkan audio ke Core 1 dengan prioritas tertinggi menjamin `0` sampel hilang walau TLS handshake atau scan Wi-Fi sedang berjalan. | Satu core untuk semua (risiko DMA overflow saat TLS). | `SONOMETRI_FINAL.ino:3536-3537` |
| 21 | **Fase startup tunggal `HARDWARE STARTUP` -> `SYNCING UTC` -> `START :00 (XXS)`** | Pengguna cukup melihat 1 fase, dan tahu persis berapa detik lagi pengukuran dimulai. Mikrofon dinyalakan setelah Wi-Fi tersambung agar lonjakan RF saat boot tidak masuk sinyal. | 3 fase terpisah (membingungkan). | `drawStartState()`, urutan `setup()` |

### 18.5 Penyimpanan, Cloud, & Website

| # | Keputusan | Alasan | Alternatif yang Ditolak | Bukti / Lokasi |
| :-- | :-- | :-- | :-- | :-- |
| 22 | **CSV lokal 46 kolom, cloud 47 kolom, semua tipe data eksplisit** | `timestamp_utc` = `YYYY-MM-DD HH:MM:00` (langsung DateTime di Excel), angka murni float/int tanpa satuan di sel, enum string untuk karakteristik, sel kosong untuk nilai tidak valid. Cloud menambah `seq`, `geo_lat`, `geo_lon` dan memakai `device_id`. | ISO-8601 `T...Z` di CSV (Excel membacanya sebagai teks). JSON API tetap ISO-8601 untuk PostgreSQL. | `sonometri_minute.h`, `store.js fmtExcelUtc` |
| 23 | **LittleFS auto-rotasi di 88%** | Operasi 24/7 tidak pernah macet saat flash penuh (`~16 - 17 hari` data), sisa 12% untuk wear-leveling. | Berhenti menulis saat penuh. | `appendMinuteCsv()` |
| 24 | **Antrean cloud persisten di flash, maks 180 baris (3 jam), hapus hanya setelah ACK** | Tahan mati listrik/reboot; data tidak hilang saat Wi-Fi putus. Server idempoten (`ON CONFLICT (device_id, recorded_at) DO NOTHING`) sehingga kirim ulang tidak membuat duplikat. | Antrean RAM (hilang saat reboot). | `kMaxCloudPendingLines = 180u` |
| 25 | **Hanya kirim rekap 60 s, push live 4 s dimatikan (`kEnableCloudLiveOnlyPush = false`)** | Kuota Neon gratis `5 GB/bulan` egress. Rekap menit memakai `< 100 MB/bulan` untuk 3 node. | Push spektrum tiap 1 s / 4 s (pernah menghabiskan `96%` kuota dalam 4 hari). | `SONOMETRI_FINAL.ino:2619` |
| 26 | **Stagger upload Node-1 `+1 s`, Node-2 `+4 s`, Node-3 `+7 s`** | Menghindari 3 TLS handshake + 3 insert Neon di detik yang sama. | Semua kirim di `:00`. | `cloudStaggerSecForNode()` |
| 27 | **Website: `oct31` diambil atomik di query SQL yang sama dengan LAeq/LZeq/F** | Sebelumnya cache skalar dan cache spektrum punya TTL sendiri, sehingga angka menit baru bisa tampil bersama grafik menit lama. Sekarang satu baris = satu sumber kebenaran; diverifikasi `LZeq` hasil jumlah 31 batang = `48,83 dB` vs `LZeq` tampil `48,84 dB`. | 2 cache terpisah (bug 31 Des 2026). | `queryRecentScalar()` (`ROW_NUMBER() = 1`), `history.js` |
| 28 | **Live tick web tiap 10 s, `cache: 'no-store'`, jeda saat tab tersembunyi** | Data baru hanya datang tiap 60 s; polling 10 s cukup menangkapnya dalam `< 15 s` tanpa membebani Neon. | Polling 1 s (boros egress). | `index.html` `setInterval(fetchLiveTick, 10000)` |
| 29 | **Tooltip jam menampilkan `X/60 menit terekam`, bukan label "B200: Tidak lengkap"** | Informasi faktual netral; label status evaluatif dihapus atas permintaan. | Label `Lengkap/Tidak lengkap`. | commit `3131f54` |
| 30 | **Tidak menyentuh tampilan SLM utama web** | Permintaan eksplisit pengguna; perbaikan web dibatasi ke bug (`fmtHz` 10/20 kHz, sinkronisasi spektrum, CSV). | | |

### 18.6 Status Pemenuhan Spesifikasi per 1 Januari 2027

| Aspek | Status | Catatan |
| :-- | :-- | :-- |
| DSP, filter bank 31 pita, LAeq/LZeq/F | **Memenuhi** | Terverifikasi live (1 kHz, 16 kHz, 300 Hz, pink noise) |
| Sinkronisasi UTC & rekap 60 s | **Memenuhi** | Timestamp identik ESP32 vs cloud (uji 16:44:00 UTC) |
| Penyimpanan offline >= 14 hari | **Memenuhi** | `~16 - 17 hari` + auto-rotasi |
| Konsistensi ESP32 -> CSV -> Cloud -> Web | **Memenuhi** | Identik sampai 2 desimal |
| Node-1 | **Siap** | Mikrofon aktif |
| Node-2 | **Firmware siap** | Saat cek 17:00 UTC, INMP441 belum mengirim sinyal (`-34,74 dB`); periksa kabel `SCK/WS/SD/VDD/GND` |
| Node-3 | **Belum di-flash** | Jalankan `upload_sonometri.ps1 -Upload -FlashOnly -Port COMx` lalu CLI `node Node-3` |
| Kalibrasi akhir vs SLM kelas 1 / kalibrator 94 dB | **Belum** | `Layer1po` masih baseline `-25,58 dB` |
| EMI 315 Hz di hardware | **Belum** | Perlu RC decoupling & star-power di PCB final |


### 18.7 Evaluasi Pemilihan ESP32-S3-WROOM-1-N16R8, Eksploitasi 8 MB Octal PSRAM untuk Sampling, & Penolakan Event Audio Recorder `.WAV` (1 Januari 2027, 09:55 WIB)

1. **Mengapa `ESP32-S3-WROOM-1-N16R8` Sudah Optimal (Sweet-Spot Terbaik)**:
   - Varian **`N16R8` (16 MB QIO Flash + 8 MB Octal PSRAM)** sudah berada di kelas teratas lini resmi `ESP32-S3-WROOM-1`.
   - Varian lebih besar seperti `N32R8V` (32 MB Flash) tidak diperlukan karena firmware aplikasi baru memakai `42%` (`1,27 MB` dari `3 MB`) dan LittleFS `9,87 MB` sudah memuat `16 - 17 hari` CSV 31-pita.
   - Chip di atasnya seperti `ESP32-P4` (400 MHz dual RISC-V) tidak memiliki Wi-Fi internal sehingga justru menambah IC/komponen eksternal.
   - **Upgrade hardware yang lebih relevan di tahap PCB/outdoor**:
     - Memakai modul **`ESP32-S3-WROOM-1U-N16R8`** (konektor antena eksternal IPEX/u.FL) untuk casing outdoor atau lokasi jauh dari router Wi-Fi (`+3` sampai `+6 dB` margin sinyal).
     - Memakai **board non-CAM / Custom PCB** (tanpa jalur kamera OV5640 yang tidak dipakai) dengan rail daya `3,3 V` + LDO/RC decoupling terpisah untuk INMP441 dan OLED agar EMI `315 Hz` hilang tuntas di level hardware.

2. **Arsitektur Memori Hibrida: Menjaga Real-Time di Internal SRAM sambil Mengeksploitasi `8 MB Octal PSRAM` (`7,98 MB` Bebas)**:
   - **Jalur Real-Time Kritis Tetap di Internal SRAM (`512 KB`)**: DMA I2S0 (`32 KB`) dan state filter bank IIR 31-pita (`1.872 B`) wajib berada di Internal SRAM agar bebas *cache-miss* bus OPI SPI saat Flash LittleFS menulis atau Wi-Fi/TLS sedang aktif (`0` dropped samples).
   - **Eksploitasi `7,98 MB` Octal PSRAM Bebas untuk Sampling & Analisis Tingkat Lanjut (Tetap Privacy-Preserving)**:
     - **Buffer Jendela Penuh `96.000` Sampel (`384 KB` `float32` = `< 5%` PSRAM)**: Menampung satu blok penuh 2 detik audio mentah di PSRAM untuk analisis spektrum resolusi tinggi (`0,5 Hz`) secara *on-demand* (saat kalibrasi/inspeksi nada) tanpa mengganggu jalur akuisisi real-time Core 1.
     - **Tensor Arena & Mel-Spectrogram TinyML (`300 KB - 1 MB` di PSRAM)**: Saat klasifikasi sumber suara di edge diaktifkan, seluruh tensor arena `TFLite Micro` dan matriks spektrogram 2D ditempatkan di PSRAM sehingga heap Internal SRAM untuk Wi-Fi/TLS tetap lega.
     - **Ring Buffer Histori Metrik 2-Detik di RAM**: Menyimpan ribuan snapshot `2 detik` (`LAeq`, `LZeq`, 31 pita) di PSRAM untuk pemantauan grafik resolusi tinggi di web lokal dengan `0` keausan Flash.

3. **Alasan Penolakan Fitur Event Audio Recorder (`.WAV` Ring Buffer) secara Kuantitatif & Etis**:
   - **Privacy-by-Design**: Sebagai instrumen pemantau kebisingan lingkungan/kampus/permukiman sesuai semangat IEC 61672, alat sengaja hanya menyimpan besaran energi akustik dan karakter fisika sinyal (Konsep C: `IMPULSIVE`, `FLUCTUATING`, `STEADY`, `TONAL`, `LOW FREQ NOISE`, `BROADBAND`), tanpa pernah merekam suara/percakapan manusia.
   - **Simulasi Kasus Bising 2 Jam Nonstop** (hujan deras, proyek konstruksi, atau lalu lintas padat):
     - **Event Audio Recorder `.WAV` (`48 kHz`, 16-bit PCM = `96 KB/s`)**: 2 jam = **`~691 MB`**. Partisi LittleFS (`9,87 MB`) langsung **penuh dalam 1 menit 42 detik**, memicu penulisan Flash terus-menerus, peningkatan suhu, boros baterai, dan risiko mengganggu pencatatan CSV utama.
     - **Arsitektur SONOMETRI Aktif (Rekap 60s + 31 Pita + Konsep C)**: 2 jam = hanya **`120` baris CSV = `~45 KB`** (**`0,45%`** dari LittleFS), suhu tetap dingin, daya hemat, dan profil kebisingan tetap terekam utuh.


### 18.8 Perbandingan Multi-Platform (ESP32-S3 N16R8 vs STM32F4/H7, Teensy 4.1, RP2350, ESP32 Classic, & Raspberry Pi) (1 Januari 2027, 10:12 WIB)

Untuk menjawab secara objektif mengapa **`ESP32-S3-WROOM-1-N16R8`** dipilih sebagai pemroses utama sistem **3-Node SONOMETRI** dibandingkan alternatif MCU/SBC populer lainnya:

| Parameter | **ESP32-S3 N16R8 (Dipilih)** | **STM32F407 / F411** | **STM32H743 / H750** | **Teensy 4.1 (i.MX RT1062)** | **RP2350 (Pico 2 W)** | **ESP32 Classic** | **RPi Zero 2 W / RPi 4** |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **CPU & Arsitektur** | **Dual-Core LX7 240 MHz** | Single Cortex-M4F 100 - 168 MHz | Single Cortex-M7F 480 MHz | Single Cortex-M7 600 MHz | Dual Cortex-M33 150 MHz | Dual LX6 240 MHz | Quad Cortex-A53/A72 1 - 1,5 GHz |
| **FPU & Akselerasi DSP** | **FP32 Hardware + Vector SIMD (PIE)** | FP32 + CMSIS-DSP | **FP64 + FP32** + CMSIS-DSP | **FP64 + FP32** | FP32 + DSP ext | FP32 (tanpa Vector SIMD) | FP64 + NEON SIMD |
| **Internal SRAM** | **512 KB** | 128 - 192 KB | **1 MB** (H743) | **1 MB** | 520 KB | 520 KB | 512 MB - 4 GB (LPDDR) |
| **PSRAM On-Module** | **8 MB Octal PSRAM (terintegrasi)** | **0** (butuh IC eksternal) | **0** (butuh SDRAM eksternal) | 0 (harus solder manual) | **0** | 0 (WROVER max 4 MB QSPI) | RAM sistem |
| **Flash Internal** | **16 MB** (LittleFS 9,87 MB = 16 hari) | 512 KB - 1 MB (wajib SD card) | 128 KB - 2 MB (wajib QSPI/SD) | 8 MB (+ slot SD) | 4 MB (sempit tanpa SD) | 4 MB (sempit untuk log) | Wajib MicroSD (OS Linux) |
| **I2S 24-bit Hardware** | **2x I2S + GDMA native** | 2x I2S/SPI + DMA | 4x SAI/I2S + DMA | 2x I2S/TDM + DMA | Tidak ada (emulasi PIO) | 2x I2S + DMA | 1x I2S (driver ALSA) |
| **Wi-Fi + TLS + SNTP Built-in** | **YA (2,4 GHz + WPA2-EAP eduroam + HW AES/SHA)** | **TIDAK** (wajib modul Wi-Fi luar) | **TIDAK** (wajib modul Wi-Fi luar) | **TIDAK** (wajib modul luar) | Ya (CYW43439, EAP terbatas) | Ya (tanpa USB CDC native) | Ya (Linux stack) |
| **Daya Aktif Total (DSP + Wi-Fi)** | **`~0,75 - 0,85 W`** (10 Ah > 24 jam) | `~0,6 - 0,9 W` (+ modul Wi-Fi) | `~1,0 - 1,5 W` (+ modul Wi-Fi) | `~0,9 - 1,3 W` (+ modul Wi-Fi) | `~0,5 - 0,7 W` | `~0,8 - 1,0 W` | **`2,5 - 5,0 W`** (boros baterai) |
| **Ketahanan Mati Listrik** | **Sangat tinggi** (FreeRTOS + LittleFS) | Sangat tinggi | Sangat tinggi | Sangat tinggi | Sangat tinggi | Sangat tinggi | **Rendah** (SD Linux rentan corrupt) |
| **Estimasi Biaya / Node Siap Cloud** | **`~Rp 100 - 130 rb`** | `~Rp 200 - 300 rb` (+ Wi-Fi) | `~Rp 380 - 550 rb` (+ Wi-Fi) | `~Rp 650 - 800 rb` (+ Wi-Fi) | `~Rp 130 - 180 rb` (+ SD) | `~Rp 70 - 100 rb` | `~Rp 450 rb - 1,3 jt` |

#### Kesimpulan Rasionalitas Pemilihan `ESP32-S3-WROOM-1-N16R8`:
1. **Mengapa STM32 (F4 / H7 / WB) Tidak Dipilih**: Tidak ada Wi-Fi built-in (termasuk seri STM32WB yang hanya BLE/Zigbee), sehingga wajib menambah chip Wi-Fi kedua (2 MCU, 2 firmware, 2 jalur power, harga naik 2 - 3x per node). Selain itu, CPU 480 MHz FP64 pada STM32H7 *overkill* karena filter bank 31-pita kita sudah mencapai galat `< 0,16 dB` hanya dengan beban CPU **`37,7%`** pada ESP32-S3, dan batas akurasi fisik ada pada kapsul MEMS INMP441.
2. **True Single-Chip Autonomous Node**: Satu modul ber-shield logam menggabungkan Dual-Core 240 MHz + 16 MB Flash + 8 MB Octal PSRAM + I2S GDMA + Wi-Fi WPA2-Enterprise (`eduroam`) + akselerator TLS hardware pada daya `< 0,85 W`.
3. **Isolasi Dual-Core Deterministik**: Core 1 (Pri 6) khusus menangani akuisisi I2S 48 kHz + DSP 31-pita, sementara Core 0 (Pri 1) menangani Wi-Fi/TLS/SNTP sehingga terbukti **0 dropped samples**.
4. **Headroom `8 MB Octal PSRAM` (`7,98 MB` Bebas) & `16 MB` Flash Built-in**: Memberi retensi offline `16 - 17 hari` tanpa MicroSD wajib serta ruang ekspansi sampling `96.000` sampel / TinyML tanpa perlu desain jalur SDRAM eksternal di PCB.
5. **Skalabilitas Biaya 3 Node**: Total biaya 3 node ESP32-S3 N16R8 (`~Rp 350 rb`) lebih rendah daripada 1 unit STM32H7 + modul Wi-Fi maupun 1 unit Raspberry Pi 4, dengan 1 codebase firmware tunggal.


---

## 19. Audit End-to-End Backend, Dual-Coordinate Anti-Theft, & Sistem Alert Rp 0 Selamanya (2 Januari 2027)

Pembaruan ini mendokumentasikan evolusi menyeluruh sisi web dan backend cloud **`https://sonometri.vercel.app`** agar mudah dipahami pengguna awam, tahan pencurian perangkat lapangan, terintegrasi penuh dengan **Pull Request #3 (`ridwan/openwa-esp32-alerts`)**, aman secara kriptografis, serta mampu mengirim notifikasi **Rp 0 selamanya** ke banyak HP secara serentak.

### 19.1 Audit & Redesign Tab `DATA` (Zero-Scroll Bento & Kejelasan Metrik KPI)
1. **Masalah Sebelumnya**: Pada tab `DATA`, terdapat angka-angka ringkasan bertumpuk dengan tanda garis miring tanpa konteks jelas (mis. `Energy Mean 76.6 / 80.7`, `41 / 51`, `85 KiB SRAM` di dalam kartu statistik akustik) serta halaman memerlukan gulir (*scroll*) vertikal.
2. **Perbaikan UI/UX (`ESP32/web/public/index.html`)**:
   - Layout tab `DATA` diubah menjadi **Zero-Scroll Single-Screen Bento Grid** (`height: calc(100vh - 102px)`) sehingga grafik tren, kartu metrik, status lokasi/keamanan, dan tabel ringkas langsung terlihat dalam 1 layar tanpa menggulir.
   - Seluruh angka KPI dipisah tegas dan diberi label deskriptif manusiawi: **`LAeq Mean`** (beserta rentang Min/Max), **`LZeq Mean`** (beserta selisih **`LZeq - LAeq`** untuk indikasi bising frekuensi rendah), **`Median LAeq / LZeq`**, **`Over 55 dBA / Over 70 dBA`** (persentase pelampauan baku mutu), sementara **`Node RAM` (`SRAM Free`)** dipindahkan ke bar kesehatan sistem di bagian atas agar tidak tercampur dengan metrik akustik.
   - Halaman utama **`SLM` (`#sec-slm`)** tidak diubah sama sekali sesuai komitmen menjaga tampilan standar Sound Level Meter.

### 19.2 Arsitektur Dual-Coordinate Location (`Auto` / `GPS` / `Manual`), Fix Bug `bssid`, & Anti-Theft Geofence
1. **Penemuan & Perbaikan Bug Tersembunyi (`ESP32/web/lib/store.js`)**:
   - Firmware `SONOMETRI_FINAL.ino` mengirim array `wifi_aps` dengan properti `"bssid"`, sedangkan backend sebelumnya hanya menyaring properti `"mac"`. Akibatnya seluruh hasil scan BSSID Wi-Fi sempat terbuang.
   - Perbaikan: normalisasi menjadi `String(a?.mac || a?.bssid || '').toUpperCase()`, sehingga fingerprint BSSID Wi-Fi dari ESP32-S3 kini terbaca 100%.
2. **Pemisahan Koordinat Terpasang (*Anchor*) vs Telemetri Langsung (*Live*)**:
   - **Installed Anchor (`DEVICE:<device_id>` di `suara_wifi_anchors`)**: Posisi resmi tempat alat dipasang. Dapat disetel dalam 3 mode lewat `/api/location` (`Auto` tanpa kunci, `GPS Lock` memakai GPS HP teknisi saat pemasangan, atau `Manual Pin` dengan nama lokasi + radius geofence `50 - 5000 m`).
   - **Live Telemetry (`ORDER BY recorded_at DESC LIMIT 1` di `suara_readings`)**: Posisi terbaru yang terus dilaporkan alat (prioritas: GPS u-blox `< 10 m` -> Wi-Fi WPS `< 50 m` -> Fingerprint Kampus -> IP Gateway `~8 km`).
3. **Logika Proteksi Pencurian (*Anti-Theft Geofence Guard*)**:
   - Menghitung jarak **Haversine** antara *Anchor* dan *Live Telemetry*.
   - **Anti-False-Alarm Coarse-IP Guard**: Jika alat belum memakai GPS dan lokasi live hanya berasal dari IP ISP (akurasi kasar `> 1 km`), sistem sengaja **tidak** membunyikan alarm palsu *moved*. Alarm `ALERT_MOVED` hanya aktif jika sumber lokasi live akurat dan melampaui radius geofence.
   - **Deteksi Guncangan (`ALERT_TAMPER`)**: Jika alat merekam lonjakan mekanis `LAFmax >= 105 dB` sesaat sebelum tiba-tiba offline, status berubah menjadi `ALERT_TAMPER`.

### 19.3 Diagram Blok Arsitektur Backend Terpadu SONOMETRI

```mermaid
flowchart TB
    subgraph L1["1. EDGE LAYER - 3 Node SONOMETRI (ESP32-S3-WROOM-1-N16R8)"]
        direction LR
        N1["SONOMETRI Node-1\nsonometri-esp32s3-01"]
        N2["SONOMETRI Node-2\nsonometri-esp32s3-02"]
        N3["SONOMETRI Node-3\nsonometri-esp32s3-03"]
    end

    subgraph L2["2. INGEST & DECISION LAYER - Vercel Serverless"]
        direction LR
        ING["INGEST & GEOFENCE API\nPOST /api/ingest\nGET & POST /api/location"]
        ENG["MESIN ALERT TERPADU\nlib/alerts.js + /api/alerts\n(Bearer SONOMETRI_ALERT_KEY)"]
        ING -->|"Trigger Evaluasi"| ENG
    end

    subgraph L3["3. STORAGE LAYER - Neon PostgreSQL 16 (Permanen)"]
        direction LR
        DB_D[("DATA & LOKASI\n1. suara_readings\n2. suara_live_spectrum\n3. suara_wifi_anchors")]
        DB_Q[("STATE & ANTREAN ALERT\n4. suara_alert_cursor\n5. suara_alert_queue")]
    end

    subgraph L4["4. SERVING & DISPATCH LAYER"]
        direction LR
        SERVE["READ, CACHE & EXPORT API\n/api/history (L1/L2 Cache)\n/api/export.csv & /api/metrics"]
        DISP["MULTI-ADAPTER DISPATCHER\nFan-Out Paralel Rp 0 Selamanya"]
    end

    subgraph L5["5. PENGGUNA & PENERIMA NOTIFIKASI"]
        direction LR
        WEB["WEB DASHBOARD & EXCEL\nhttps://sonometri.vercel.app\nTab SLM + DATA Zero-Scroll + Peta"]
        NTFY["UTAMA AKTIF: ntfy.sh Push\nRp 0 Selamanya - Multi-HP\nTap -> Buka Dashboard"]
        OPT["OPSIONAL / BACKUP\nTelegram Bot (Rp 0)\nOpenWA PR #3 (Grup WA)\nCallMeBot WA"]
    end

    L1 -->|"HTTPS JSON + Wi-Fi BSSID"| ING
    ING --> DB_D
    ENG --> DB_Q
    DB_D --> SERVE
    DB_Q --> DISP
    SERVE --> WEB
    DISP -->|"Push Real-Time"| NTFY
    DISP -.->|"Fan-Out / Cloud Pull"| OPT

    classDef edge fill:#e8f1fb,stroke:#0054a6,stroke-width:2px,color:#0f172a
    classDef api fill:#eef2ff,stroke:#1b2a6b,stroke-width:2px,color:#0f172a
    classDef db fill:#ecfeff,stroke:#0891b2,stroke-width:2px,color:#0f172a
    classDef active fill:#ecfdf5,stroke:#059669,stroke-width:2.5px,color:#064e3b
    classDef opt fill:#fffbeb,stroke:#d97706,stroke-width:1.5px,stroke-dasharray: 4 3,color:#78350f

    class N1,N2,N3 edge
    class ING,ENG,SERVE,DISP api
    class DB_D,DB_Q db
    class WEB,NTFY active
    class OPT opt
```

### 19.4 Pugh Selection Matrix & Analisis Keberlanjutan Alert Rp 0 Selamanya

Untuk menentukan arsitektur alert paling berkelanjutan, aman dari pemblokiran nomor, tanpa biaya bulanan, dan mampu mengirim ke lebih dari 1 penerima, dilakukan evaluasi dengan **Pugh Selection Matrix**:

| Kriteria Evaluasi (Bobot) | Baseline: OpenWA Lokal Saja (PR #3) | WhatsApp Cloud API Resmi Meta | CallMeBot WA Saja | Telegram Bot Saja | `ntfy.sh` Push Saja | **Hybrid Neon Queue + Multi-Adapter (Dipilih)** |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Biaya Rp 0 Selamanya (3)** | `0` (Butuh PC 24/7) | `-1` (Bayar/template) | `+1` | `+1` | `+1` | **`+1`** |
| **Uptime 24/7 Tanpa PC Menyala (3)** | `0` | `+1` | `+1` | `+1` | `+1` | **`+1`** |
| **Risiko Ban Nomor Pribadi (3)** | `0` (Risiko sesi WA) | `+1` | `+1` | `+1` | `+1` | **`+1`** |
| **Keberlanjutan & Anti Lock-in (3)** | `0` | `0` | `-1` (Slot publik penuh*) | `+1` | `+1` (Open Source) | **`+1`** |
| **Multi-Penerima / Grup Tim (2)** | `0` (Grup WA) | `+1` | `0` (Daftar key) | `+1` | `+1` (Broadcast) | **`+1`** |
| **Kompatibilitas PR #3 & 3 Node (2)** | `0` (1 Node SQLite) | `-1` | `0` | `0` | `0` | **`+1`** (Cloud Pull 3 Node) |
| **Skor Terbobot Total** | **`0`** | **`+4`** | **`+6`** | **`+14`** | **`+14`** | **`+16` (Pemenang)** |

*\*Verifikasi live pada `2 Januari 2027`: halaman resmi CallMeBot menampilkan status `"The bot is currently full. Please check back in a few days"` sehingga pendaftaran kunci baru sedang tertutup. Karena arsitektur kita bersifat **Multi-Adapter**, kita langsung mengaktifkan **`ntfy.sh`** sebagai kanal utama **Rp 0 selamanya** hari ini tanpa menunggu pihak ketiga mana pun.*

**Mengapa `ntfy.sh` + Hybrid Neon Queue adalah Pilihan Paling Berkelanjutan:**
1. **Benar-Benar Rp 0 Selamanya**: Server publik `ntfy.sh` gratis tanpa akun dan tanpa kartu kredit dengan limit burst 60 pesan (jauh di atas kebutuhan alert hysteresis SONOMETRI).
2. **100% Open Source (Apache 2.0 / GPLv2)**: Jika suatu hari kebijakan server publik berubah, backend SONOMETRI cukup mengganti 1 environment variable `NTFY_URL` ke server *self-hosted* tanpa mengubah 1 baris kode pun.
3. **Broadcast Multi-HP Otomatis**: Cukup 1x push HTTP dari Vercel Serverless, semua HP tim yang subscribe topik privat `SONOMETRI` langsung berbunyi dalam `< 1 detik`, dan mengetuk notifikasi langsung membuka `https://sonometri.vercel.app/`.

### 19.5 Integrasi Pull Request #3 (`ridwan/openwa-esp32-alerts`)
Seluruh kontribusi Ridwan pada PR #3 digabungkan utuh ke branch `main` tanpa merusak kompatibilitas mode lokal aslinya:
- **`ESP32/web/local-server.mjs`**: Diperbarui dengan `PRAGMA busy_timeout = 5000` dan sinkronisasi aman saat diakses paralel bersama worker lokal.
- **`ESP32/web/openwa-alerts.mjs`**: Ditingkatkan menjadi **Dual-Mode** - mode asli SQLite lokal (jika `CLOUD_ALERTS_URL` kosong) dan **Mode Cloud Pull** (`CLOUD_ALERTS_URL=https://sonometri.vercel.app/api/alerts`) yang menarik antrean dari **seluruh 3 node** di Neon PostgreSQL, serta mendukung banyak target chat/grup WA (dipisah koma pada `OPENWA_CHAT_ID`).
- **State Machine Hysteresis & Lifecycle**: Aturan ambang `75 dBA` dengan re-arm `72 dBA` (`hysteresis = 3 dBA`), umur pesan `300 s` (`expired`), dan pemulihan status `sending` macet (`unknown`) diadopsi 100% ke mesin cloud `ESP32/web/lib/alerts.js`.
- **Verifikasi Pengujian Otomatis**: `node --test ESP32/tests/web/test_cloud_alerts.mjs ESP32/tests/web/test_openwa_alerts.mjs` lulus **`3/3 PASS (0 fail)`**.

### 19.6 Audit Keamanan & Standarisasi Identitas `SONOMETRI`
1. **Standarisasi Label & Header `SONOMETRI`**: Seluruh pesan notifikasi, judul push (`SONOMETRI | Peringatan Kebisingan`, `SONOMETRI | ALERT ANTI-THEFT`, `SONOMETRI | Test Koneksi Alert`), label node (`SONOMETRI Node-1`, `SONOMETRI Node-2`, `SONOMETRI Node-3`), serta topik privat `NTFY_TOPIC` (`sonometri-ta22-<10_hex_acak>`) diseragamkan di bawah identitas **SONOMETRI**, sambil menjaga kompatibilitas backward `sonometri-rpi4-01` pada data historis database.
2. **Isolasi Proteksi Token Admin (`SONOMETRI_ALERT_KEY`)**:
   - Endpoint `POST /api/alerts` (`test` / `finish`) dan `GET /api/alerts?action=claim` dilindungi Bearer token `SONOMETRI_ALERT_KEY` dengan perbandingan *constant-time* `timingSafeEqual(sha256(...))`.
   - Dipisahkan dari `INGEST_API_KEY` agar pemblokiran spam dari internet terhadap `/api/alerts` sama sekali tidak memutus jalur pengiriman data `POST /api/ingest` dari Node-1, Node-2, dan Node-3 yang sudah ter-flash di lapangan.
3. **Zero Secrets in Git**: Baik `NTFY_TOPIC` (berentropi `40-bit` acak) maupun `SONOMETRI_ALERT_KEY` (berentropi `96-bit` acak) hanya tersimpan terenkripsi sebagai **Type: Secret** pada Vercel Production Environment Variables (`wlmois-projects/sonometri`), dan tidak pernah ditulis ke repository publik.


---

## 20. Kurasi Workspace, Redesign Compact UI, Audit 3D CAD IP65/IP66, & Interactive ESP32-S3 PCB Studio (2 Januari 2027, 12:24 - 20:31 WIB)

Bab ini mencatat seluruh rangkaian pembersihan repository, peningkatan kualitas visual & konsistensi grafik pada **`https://sonometri.vercel.app`**, audit keamanan mesh 3D CAD, hingga perancangan studio wiring PCB interaktif yang seluruhnya telah terverifikasi live di Vercel Production.

### 20.1 Log Perubahan Kronologis (2 Januari 2027)

| Waktu (WIB) | Commit | Subsistem | Ringkasan Perubahan & Dampak Teknis |
| :--- | :--- | :--- | :--- |
| `12:24 WIB` | `827aa5f` | Docs & Mermaid | Merapikan diagram blok backend Mermaid di `README.md`, `ESP32/web/README.md`, dan `william.md` menjadi tata letak 2 jalur simetris bebas garis silang (*zero-crossing*). |
| `19:22 WIB` | `8d52faf` | Workspace & Git | Kurasi disk lokal & binary legacy: ukuran workspace turun dari **`~4,75 GB`** menjadi **`842,11 MB`** (hemat **`~3,91 GB` / `-82,3%`**) dengan seluruh modul aktif tetap utuh (`3/3 PASS`). |
| `19:36 WIB` | `f4ecd7d` | Web UI (`ABOUT`) | Merampingkan tab `ABOUT` (`-677 baris`) menjadi **Unified 5-Tab System Explorer** tanpa menyentuh `3D View`, `SONOMETRI Development Team STEI ITB`, maupun tab `SLM`. |
| `19:44 WIB` | `f1b7d7a` | Web UI (Global) | Fix bug CSS `var(--line)` yang hilang di `:root`, tambah font **Plus Jakarta Sans** & **JetBrains Mono**, tab navigasi desktop langsung (`SLM` \| `DATA` \| `ABOUT`), layar login `SONOMETRI`, serta indikator live Alert Rp 0 di tab `DATA`. |
| `19:47 WIB` | `897215e` | Web UI (`ABOUT`) | Mengganti diagram sempit & 4 kartu duplikat dengan **2 Block Diagram Vektor Ber-Border Hitam (`#000000`)** sesuai palet ITB (`01 - Hardware` & `02 - Software/Backend`) serta label generik **`MIC`** & **`OLED`**. |
| `19:53 WIB` | `5c4149c` | Web UI (`SLM`) | Menambahkan tautan klik resmi **`Kepmen LH 48/1996`**, memperbesar font legenda menjadi `0,88rem` bebas terpotong, dan menambahkan sumbu X & Y eksplisit (`Waktu - Jam (WIB)`) pada `24 Hour Bar Chart`. |
| `19:57 WIB` | `9827160` | Web UI (`DATA`) & API | Menyeragamkan 4 kartu KPI tab `DATA` ke palet biru ITB (tanpa warna-warni), menggabungkan 5 tombol CSV menjadi **1 Dropdown `CSV`** (`1 Jam`, `5 Jam`, `24 Jam`, `3 Hari`, `7 Hari`, `All`), serta menambahkan rentang **`'3d'` (`72 jam`)** di `ESP32/web/lib/store.js`. |
| `20:01 WIB` | `ff24ad3` | Web UI (Header) | Membersihkan navbar atas & layar login menjadi murni **`SONOMETRI`** dan menyederhanakan header tab `ABOUT` menjadi baris judul terbuka yang bersih (`Tentang SONOMETRI` / `About SONOMETRI`). |
| `20:07 WIB` | `5aa4066` | Web UI (`SLM` & `ABOUT`) | Menyamakan skala & aturan 3 warna `24 Hour Bar Chart` antara `LAeq (dBA)` dan `LZeq (dBZ)` (`< 55` Biru, `55 - 70` Oren, `>= 70` Merah) serta menambahkan panduan arti warna **Biru / Oren / Merah** di tab `ABOUT`. |
| `20:11 WIB` | `ab981f0` | Web UI (Charts) | Menyeragamkan seluruh sumbu Y grafik dB (`24H Bar LAeq/LZeq`, `Time Series`, `1/3 Octave`, `DATA 24H`) menjadi skala linear **`25` sampai `100 dB` (`step 15`: `25, 40, 55, 70, 85, 100`)** selaras dengan OLED. |
| `20:16 WIB` | `482f5d5` | 3D WebGL (`CAD`) | Audit seluruh 20 mesh `sonometri_cad_assembly.glb` (`0 NaN`, `21.940` segitiga valid), perbaikan floor grounding + `DoubleSide` + rigid axial explode, dan penambahan **Panduan 5 Langkah Rakit Kotak IP65/IP66 + Panah Arah 3D**. |
| `20:28 WIB` | `d9a7769` | Web UI (`Hardware`) | Merombak tab `Hardware & Pinout` menjadi **Interactive ESP32-S3-WROOM-1-N16R8 Vector PCB & Wiring Studio** dengan animasi jalur kabel bercahaya, integrasi blok **Modem 4G / Wi-Fi**, 3 bar memori bersegmen, dan **6 Kartu Variabel Desain Utama**. |
| `20:43 WIB` | `5b58670` | Web UI & Backend | Mengompresi header global menjadi 4 kontrol ramping, memindahkan kontrol node kontekstual ke `SLM` & `DATA`, serta membangun **Mode `Compare` Multi-Node Simultan** (`multi_node` SQL `GROUP BY device_id`) agar 2-3 node tampil bersamaan pada Time Series, 24H Bar, 1/3 Oktaf, dan Peta. |
| `20:48 WIB` | `HEAD` | Hardware & CAD UI | Menambahkan spesifikasi **MIC Extendable** (tiang maupun kabel I2S shielded melewati Gland PG9 kedap air) pada Hardware Block Diagram, PCB Wiring Studio (`EXT PG9`), Variabel Desain, dan Step 5 panduan rakit `CAD Assembly`. |

### 20.2 Kurasi Workspace & Penghematan Disk `-82,3%` (2 Januari 2027, 19:22 WIB)
1. **Sampah Lokal & Build Cache Untracked Dihapus (`~3,68 GB`)**:
   - `SONOMETRI_POC/traffic_ai/data/` (`2.261 MB`), `_archive_legacy_builds/` (`1.124 MB`), `ESP32/build/` (`225 MB`), `SONOMETRI_POC/firmware/SUARA_ESP32S3_V7/build/` (`52 MB`), `ESP32/managed_components/` (`5,3 MB`), `beforePoC.csv` (`6,6 MB`), serta sisa lokal `.Xil/`, `clockInfo.txt`, `.pytest_cache/`, dan `OCT31_IEC61260/__pycache__/`.
2. **Binary & ZIP Duplikat Dihapus dari Git (`~182 MB`)**:
   - `ESP32/arduino/` (`121,6 MB`, digantikan `SONOMETRI/SONOMETRI_FINAL/`), `ESP32/artifacts/` (`40,9 MB`), `Matlab.zip` (`17,1 MB`), `ESP32_SUARA_All_In_One.zip` (`2,8 MB`), dan `New_Software.zip` (`0,2 MB`).
   - `.gitignore` diperbarui agar folder cache build, `.Xil/`, `clockInfo.txt`, dan dataset eksperimen tidak kembali mengotori `git status`.
3. **Yang Tetap Dipertahankan Utuh (`842,11 MB`)**:
   - `SONOMETRI/SONOMETRI_FINAL/` (termasuk cache `build/` lokal agar `-FlashOnly` Node-3 tetap ~15 detik), `ESP32/web/` (Root Directory Vercel), `ESP32/tests/` (`3/3 PASS`), `SONOMETRI_POC/` (source), `Rpi4/`, `wokwi_poc/`, `Matlab/`, `B200/`, `Hardware/`, `New_Software/`, `Software/`, `docs/`, dan seluruh laporan/lampiran TA.

### 20.3 Redesign Compact Tab `ABOUT`, Dual Block Diagrams, & Indikator Warna (2 Januari 2027, 19:36 - 20:07 WIB)
1. **Unified 5-Tab System Explorer (`#aboutSystemDeck`)**:
   - Menggantikan tumpukan 15 blok / 8 accordion panjang (`~4.600 - 9.500 px`) menjadi 1 panel bertab compact: **`Overview & Arsitektur`**, **`Filter Bank Lab`**, **`Hardware & Pinout`**, **`Evolusi & Panduan`**, dan **`Standar & Referensi`**.
   - `Filter Bank Lab` otomatis berhenti (*pause*) saat tab tidak aktif (`0%` CPU latar) dan langsung melakukan resize canvas ketika tab diklik.
   - Bagian favorit **`3D View`** dan **`SONOMETRI Development Team STEI ITB`** dipertahankan utuh.
2. **Dual Block Diagrams Ber-Border Hitam (`#000000`) & Palet Website ITB**:
   - **01 - Hardware Block Diagram**: Menampilkan **`MIC (Digital I2S)`** (tidak mengunci satu tipe kapsul agar kompatibel INMP441 / ICS-43434), **`GPS u-blox (Opsional)`**, **`Daya 5V/3.3V + INA219`**, inti **`ESP32-S3-WROOM-1-N16R8`** (4 subsistem CPU/SRAM/PSRAM/Flash), **`OLED Display`**, **`Modem 4G / Wi-Fi + BSSID`**, dan **`Armada 3 Node (1 Firmware)`**.
   - **02 - Software, DSP & Cloud Backend Block Diagram**: Alur 4 tahap bebas garis silang dari Edge DSP -> 6 API Vercel (`SONOMETRI_ALERT_KEY`) -> Neon PG 16 (5 tabel + L1/L2 Cache 98,9% + Mesin Alert/Anti-Theft) -> Web Dashboard/CSV 46 Kolom, **`ntfy.sh` Rp 0 Multi-HP**, dan Adapter Backup/OpenWA PR #3.
3. **Panduan Arti Warna Biru / Oren / Merah (`Kepmen LH 48/1996`)**:
   - Ditampilkan langsung di atas kedua diagram blok pada tab `ABOUT`: **Biru (`< 55 dB`)** = Aman / Normal, **Oren (`55 - 70 dB`)** = Waspada / Sedang, dan **Merah (`>= 70 dB`)** = Bising Intens (alert HP aktif `>= 75 dBA`).

### 20.4 Konsistensi Grafik, Sumbu Y `25 - 100 dB`, & Ekspor CSV Dropdown `3 Hari` (2 Januari 2027, 19:44 - 20:11 WIB)
1. **Perbaikan Bug & Tipografi Global**:
   - Menambahkan variabel `--line: #d7e2f1` pada `:root` untuk memulihkan seluruh garis tepi kartu, peta, dan tabel pada tab `DATA`.
   - Mengaktifkan font **Plus Jakarta Sans** dan **JetBrains Mono** (`display=swap`), menambahkan tab navigasi desktop langsung (`SLM` \| `DATA` \| `ABOUT`) di header, serta membersihkan branding atas menjadi murni **`SONOMETRI`**.
2. **Dropdown Ekspor `CSV` & Dukungan Backend `3d`**:
   - Seluruh tombol ekspor diringkas menjadi 1 dropdown **`CSV`** dengan pilihan **`1 Jam`**, **`5 Jam`**, **`24 Jam`**, **`3 Hari`**, **`7 Hari`**, dan **`All`** (otomatis terikat pada filter `device_id` node aktif).
   - Menambahkan `'3d': 3 * 24 * 3600e3` pada `queryReadings()` di `ESP32/web/lib/store.js`, terverifikasi live `GET /api/export.csv?range=3d&inline=1` mengembalikan **`HTTP 200` (`121.953 bytes`)**.
3. **Penyeragaman Grafik & Sumbu Y `25 - 100 dB` (Selaras OLED)**:
   - Menambahkan tautan resmi klik **`Kepmen LH 48/1996`** pada legenda *Time Series* & *1/3 Octave*, menaikkan font legenda ke **`0,88rem`** bebas terpotong, dan menambahkan sumbu X & Y eksplisit (`Waktu - Jam (WIB)`) pada `24 Hour Bar Chart`.
   - Menyamakan warna 3 tingkat antara `LAeq (dBA)` dan `LZeq (dBZ)` (memperbaiki bug lama saat `LZeq` memakai `maxV: 105` dan hanya 2 warna Navy/Merah).
   - Menyeragamkan seluruh grafik dB (`24H Bar LAeq/LZeq`, `Time Series`, `1/3 Octave`, dan `DATA 24H Diurnal`) ke skala linear **`25, 40, 55, 70, 85, 100 dB` (`step 15`)** sehingga garis batas Kepmen **`55 dB`** dan **`70 dB`** berimpit tepat pada garis grid utama dan konsisten dengan layar OLED.

### 20.5 Audit Mesh `CAD Assembly` (20 Parts) & Panduan 5 Langkah Rakit Kotak IP65/IP66 (2 Januari 2027, 20:16 WIB)
1. **Audit Biner `ESP32/web/public/assets/models/sonometri_cad_assembly.glb`**:
   - Total **`20 / 20` mesh** (`21.940` segitiga, `414.784 bytes`, live **`HTTP 200`**), **`0 NaN`**, dan **`20/20` normal valid**.
2. **Perbaikan 3 Bug Render & Explode**:
   - **Floor Grounding**: Mengangkat root model agar `01_Base_Enclosure` (`Y = -1,515`) duduk rata pada lantai grid (`Y = -1,03`).
   - **Mesh Safety**: Mengaktifkan `THREE.DoubleSide` pada seluruh 20 mesh agar dinding casing tipis tidak tembus pandang, ditambah `polygonOffset` pada komponen rata permukaan (`Optical Glass`, `GPS Patch`, `WiFi Antenna`, `MEMS Can`).
   - **Rigid Axial Explode (`CAD_EXPLODE_VECS`)**: Mengelompokkan seluruh 20 bagian secara kaku (8 part ESP32-S3, 2 part GPS, 4 part modul depan, lid atas, tiang mic, 2 part mic digital, dan cap hujan) agar tidak ada komponen yang terlepas atau melenceng saat di-explode.
3. **Panduan 5 Langkah + Panah Arah Pemasangan 3D (`CAD_STORY_STEPS`)**:
   - Khusus mode `CAD Assembly`, tombol `Play` dan 5 titik tahap memandu langkah demi langkah perakitan ke **kotak waterproof IP65/IP66** (`150x110x70 mm` / `200x120x75 mm`) lengkap dengan panah 3D arah pemasangan: **(1)** Basis box IP65 & bor gland PG9 (`-Y`), **(2)** Turunkan ESP32-S3 & GPS ke standoff `6 - 8 mm` (`-Y`), **(3)** Geser modul depan/jendela OLED + seal silikon (`-Z`), **(4)** Tutup lid di atas O-ring gasket + 4 baut sudut (`-Y`), **(5)** Susun vertikal Gland PG9 -> Tiang Mic -> MIC Digital -> Acoustic Cap + PTFE (`-Y`).

### 20.6 Interactive ESP32-S3 PCB & Wiring Studio + Modem 4G & Variabel Desain (2 Januari 2027, 20:28 WIB)
1. **Studio PCB Vektor Interaktif 40 Pin (`ESP32-S3-WROOM-1-N16R8`)**:
   - Menggantikan foto statis dengan papan PCB vektor presisi 40 pin asli (20 pin kiri `3V3..5V`, 20 pin kanan `TX..GND`, antena meander emas, perisai RF, tombol `RST`/`BOOT`, dual USB-C `UART`/`OTG`) beserta tombol toggle **`Foto`** untuk referensi asli.
   - Dilengkapi animasi aliran sinyal tembaga bercahaya ke 6 subsistem: **`MIC (40, 41, 1)`**, **`OLED & INA219 (47, 21)`**, **`Modem 4G / Wi-Fi`** (terhubung langsung ke antena PCB + suplai 5V untuk uplink lapangan & failover Wi-Fi kampus), **`GPS (14, 2)`**, **`Power (3V3, 5V, GND)`**, dan **`Pin Terkunci (35-37 PSRAM, 19-20 USB)`**.
   - Sinkron penuh dua arah: klik/hover kartu wiring kanan, filter atas, atau klik pin langsung di papan otomatis meredupkan pin lain, menyorot jalur aktif, dan memperbarui HUD teknis.
2. **Panel Memori Bersegmen & 6 Variabel Desain Utama (`#hwDesignVars`)**:
   - Menampilkan 3 kartu memori bersegmen (`Internal SRAM 512 KiB`, `Octal PSRAM 8,00 MiB / 98,2% Free`, `SPI Flash 16,0 MiB / 16 Hari LittleFS`) dan 6 kartu variabel desain inti (`DSP 48 kHz/24-bit`, `Daya < 0,85 W`, `Modem 4G MiFi + Wi-Fi`, `Offline Buffer 16 - 17 Hari`, `Enklosur IP65/IP66`, dan `Alert Rp 0 Selamanya`).
