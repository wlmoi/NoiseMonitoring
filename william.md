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
