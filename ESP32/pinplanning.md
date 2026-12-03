# SUARA V7 — Hardware Pin Planning & Wiring Guide (ESP32-S3 WROOM N16R8 CAM)

> **Target Hardware**: **ESP32-S3-WROOM-1-N16R8 CAM (SKU ESP-0100)**  
> **Single Source of Truth**: [`ESP32/components/board_config/include/board_config.h`](components/board_config/include/board_config.h) & [`ESP32/arduino/SUARA_ESP32S3_V7/pin_config.h`](arduino/SUARA_ESP32S3_V7/pin_config.h) (keduanya diverifikasi dengan `static_assert` saat kompilasi — **0 konflik GPIO**).

---

## 1. Spesifikasi Memori & Arsitektur Hardware (ESP32-S3-WROOM-1-N16R8)

Untuk menghindari salah konfigurasi di ESP-IDF maupun Arduino IDE, bedakan keempat jenis memori pada modul **N16R8**:

| Jenis Memori | Kapasitas | Bus / Pin Terpakai | Fungsi di SUARA V7 |
| :--- | :---: | :--- | :--- |
| **Internal ROM** | 384 KiB | Internal silicon | Bootloader ROM tingkat-1 & fungsi dasar |
| **Internal SRAM** | 512 KiB | Internal silicon | Stack FreeRTOS, DMA buffer I2S (48 kHz), ISR, variabel real-time DSP |
| **SPI Flash (QIO)** | **16 MiB** | **GPIO26 – GPIO32** *(HARD RESERVED)* | Firmware (`ota_0`/`ota_1`), Web UI terkompresi, penyimpanan lokal **31 hari** (`storage`), bobot model AI (`models`), kalibrasi (`cal_nvs`) |
| **Octal PSRAM (OPI)** | **8 MiB** | **GPIO33 – GPIO37** *(HARD RESERVED)* | Frame buffer kamera OV5640, tensor arena `SUARA-AVNet-Tiny V7`, working buffer DSP/vision & FFT |

> **PERINGATAN KERAS**: Jangan pernah menghubungkan kabel apa pun ke **GPIO26–32** (Flash) atau **GPIO33–37** (Octal PSRAM). Menggunakan salah satu pin ini akan menyebabkan bootloop, crash PSRAM, atau gagal flash.

---

## 2. Daftar Pin Terlarang & Strapping (System Reserved)

| GPIO | Fungsi Sistem | Aturan Wajib |
| :---: | :--- | :--- |
| **GPIO26 – GPIO32** | Internal 16 MiB QIO SPI Flash | **HARD RESERVED — JANGAN DIPAKAI** |
| **GPIO33 – GPIO37** | Internal 8 MiB Octal PSRAM (N16R8) | **HARD RESERVED — JANGAN DIPAKAI** |
| **GPIO22 – GPIO25** | Tidak keluar di modul WROOM-1 | **TIDAK TERSEDIA** |
| **GPIO19, GPIO20** | Native USB D- / D+ (USB Serial/JTAG) | **RESERVED** untuk flashing & serial monitor USB-OTG |
| **GPIO43, GPIO44** | UART0 TX / RX (USB-UART bridge) | **RESERVED** untuk log ROM & serial console |
| **GPIO0** | Boot strapping (`LOW` = download mode) | Hanya tombol `BOOT` bawaan board; jangan ditarik LOW saat power-on |
| **GPIO3** | JTAG signal source strapping | **STRAPPING** — biarkan kosong |
| **GPIO45** | `VDD_SPI` voltage strapping (`LOW` = 3.3 V, `HIGH` = 1.8 V) | **KRITIS — JANGAN PERNAH PULL-HIGH SAAT BOOT!** (risiko merusak Flash 3.3 V) |
| **GPIO46** | Boot mode & ROM log strapping | **STRAPPING** — biarkan kosong |

---

## 3. Wiring Sensor Utama (Wajib)

### 3.1 Mikrofon Digital I2S — **INMP441** (`I2S_NUM_0`)

| Pin INMP441 | Hubungkan ke ESP32-S3 | Keterangan & Syarat Elektris |
| :---: | :---: | :--- |
| **VDD** | **3.3 V** | Rail 3.3 V bersih + kapasitor decoupling lokal **100 nF keramik + 10 µF** sedekat mungkin dengan pin VDD/GND INMP441. **JANGAN ke 5 V!** |
| **GND** | **GND** | Jalur pendek ke star-ground ESP32-S3 |
| **SCK (BCLK)** | **GPIO40** | Bit Clock I2S0 ($48\text{ kHz} \times 64 = 3.072\text{ MHz}$); opsional resistor seri 33 Ω |
| **WS (LRCLK)** | **GPIO41** | Word Select I2S0 ($48.0\text{ kHz}$) |
| **SD (DOUT)** | **GPIO1** | Serial Data In + **WAJIB resistor pull-down eksternal 100 kΩ dari SD ke GND** agar tidak floating saat tri-state |
| **L/R** | **GND** *(atau 3.3 V)* | Hubungkan ke **GND** untuk kanal Kiri (Left). Firmware mendukung auto-detect kanal L/R |

> **Aturan Kabel Mikrofon**: Panjang kabel INMP441 maksimal **15–20 cm**, dipilin (*twisted*) dengan GND, dan dijauhkan dari antena Wi-Fi serta kabel pita (*ribbon*) kamera OV5640 untuk mencegah interferensi RF/EMI.

---

### 3.2 Kamera Onboard — **OV5640 DVP** (Konektor FFC Bawaan Board)

Jalur ini sudah terhubung di PCB **ESP32-S3-WROOM-1-N16R8 CAM (SKU ESP-0100 / layout Freenove)**. Matikan daya sebelum memasang pita FFC kamera.

| Sinyal Kamera | GPIO ESP32-S3 | Arah | Catatan |
| :--- | :---: | :--- | :--- |
| `CAM_XCLK` | **GPIO15** | Output (20 MHz) | Master clock kamera |
| `CAM_PCLK` | **GPIO13** | Input | Pixel clock |
| `CAM_VSYNC` | **GPIO6** | Input | Vertical sync |
| `CAM_HREF` | **GPIO7** | Input | Horizontal reference |
| `CAM_SIOD (SDA)` | **GPIO4** | Bidir (SCCB) | Bus I2C khusus kamera (terpisah dari Aux I2C) |
| `CAM_SIOC (SCL)` | **GPIO5** | Output (SCCB) | Clock I2C khusus kamera |
| `CAM_D0 (Y2)` | **GPIO11** | Input | DVP Data bit 0 |
| `CAM_D1 (Y3)` | **GPIO9** | Input | DVP Data bit 1 |
| `CAM_D2 (Y4)` | **GPIO8** | Input | DVP Data bit 2 |
| `CAM_D3 (Y5)` | **GPIO10** | Input | DVP Data bit 3 |
| `CAM_D4 (Y6)` | **GPIO12** | Input | DVP Data bit 4 |
| `CAM_D5 (Y7)` | **GPIO18** | Input | DVP Data bit 5 |
| `CAM_D6 (Y8)` | **GPIO17** | Input | DVP Data bit 6 |
| `CAM_D7 (Y9)` | **GPIO16** | Input | DVP Data bit 7 |
| `CAM_PWDN` / `RESET` | **-1** | N/A | Tidak memakai GPIO (dikelola hardware board) |

---

## 4. Periferal Opsional (Terisolasi & Bebas Konflik)

Semua periferal opsional default-nya **nonaktif / auto-detect** agar board tetap bisa boot dan berjalan normal meskipun modul tambahan belum dipasang.

### 4.1 Bus Aux I2C (`I2C_NUM_1`) — **OLED 1.3" 128×64**, **INA219**, **RTC (DS3231/PCF8563)**, **BME280/SHT3x**

Terpisah total dari bus SCCB kamera (`GPIO4/5`) sehingga tidak pernah mengganggu timing frame kamera. Tambahkan resistor pull-up **4.7 kΩ ke 3.3 V** jika modul breakout belum memiliki pull-up internal. Semua perangkat I2C di bawah bisa **diparalel** pada `GPIO47` (SDA) dan `GPIO21` (SCL) karena alamat I2C-nya unik:

| Sinyal | GPIO ESP32-S3 | Alamat I2C | Perangkat & Fungsi |
| :--- | :---: | :---: | :--- |
| `AUX_I2C_SDA` | **GPIO47** | **`0x3C` / `0x3D`** | **OLED 1.3" 128×64 I2C 4-Pin (SH1106/SSD1306)** — layar lokal LAeq/LCeq/kendaraan/FPS/IP (`VCC=3.3 V`, `GND=GND`) |
| `AUX_I2C_SCL` | **GPIO21** | `0x40` | **INA219** — pengukuran daya (V/mA/mW) |
| *(Paralel SDA/SCL)* | **GPIO47 / 21** | `0x68` / `0x76` | **DS3231 RTC** (`0x68`, UTC tahan mati listrik) & **BME280** (`0x76`, suhu/kelembapan) |

> **Catatan OLED 1.3"**: Modul OLED 1.3" umumnya menggunakan chip **SH1106** (offset kolom +2). Sketch `SUARA_ESP32S3_V7` sudah dilengkapi driver bawaan **auto-detect SH1106 (`0x3C`/`0x3D`)** tanpa perlu install library tambahan (ubah `kOledUseSsd1306 = true` hanya jika memakai OLED 0.96" SSD1306). Selalu sambungkan **VCC OLED ke 3.3 V** (bukan 5 V).

### 4.2 Modul GPS (`UART_NUM_1`, 9600 baud NMEA)

| Sinyal | GPIO ESP32-S3 | Koneksi ke Modul GPS (NEO-6M/7M/M8N) |
| :--- | :---: | :--- |
| `GPS_UART_RX` | **GPIO14** | Sambung ke pin **TX** modul GPS (logika 3.3 V) |
| `GPS_UART_TX` | **GPIO2** | Sambung ke pin **RX** modul GPS (opsional) |

### 4.3 Slot MicroSD Onboard (1-Bit SDMMC) & Catatan Pin GPIO40

| Sinyal MicroSD | GPIO Onboard | Status di SUARA |
| :--- | :---: | :--- |
| `SDMMC_CMD` | **GPIO38** | Nonaktif default |
| `SDMMC_CLK` | **GPIO39** | Nonaktif default |
| `SDMMC_D0` | **GPIO40** *(di PCB board)* | **Konflik fisik dengan INMP441 SCK (`GPIO40`)** — **kosongkan slot MicroSD** saat memakai layout standar! |

> **Tips jika butuh MicroSD + INMP441 bersamaan**: Pindahkan kabel `INMP441 SCK` dari `GPIO40` ke **GPIO42** (saat ini **FREE/SPARE**), lalu ubah `kI2sSckPin = 42` dan `kSdD0Pin = 40` di `board_config.h` / `pin_config.h`. Dengan begitu slot MicroSD 1-bit (`38/39/40`) dan INMP441 (`42/41/1`) dapat aktif bersamaan tanpa konflik.

### 4.4 Status RGB LED Onboard

| Sinyal | GPIO ESP32-S3 | Keterangan |
| :--- | :---: | :--- |
| `RGB_LED` (WS2812) | **GPIO48** | Opsional; verifikasi silkscreen board sebelum diaktifkan |

---

## 5. Peta Lengkap GPIO 0 – GPIO 48 (Zero-Conflict Matrix)

| GPIO | Penugasan SUARA | Subsistem | Status | Catatan |
| :---: | :--- | :--- | :--- | :--- |
| **0** | `BOOT` Button | System | Strapping | Jangan pull LOW saat boot |
| **1** | `I2S0_SD` | **INMP441** | **AKTIF** | Data mikrofon + wajib 100 kΩ pull-down |
| **2** | `UART1_TX` | GPS (Opsional) | Opsional | ESP TX → GPS RX |
| **3** | — | System | Strapping | JTAG strap — jangan dipakai |
| **4** | `CAM_SIOD (SDA)` | **OV5640** | **AKTIF** | Onboard kamera SCCB |
| **5** | `CAM_SIOC (SCL)` | **OV5640** | **AKTIF** | Onboard kamera SCCB |
| **6** | `CAM_VSYNC` | **OV5640** | **AKTIF** | Onboard kamera |
| **7** | `CAM_HREF` | **OV5640** | **AKTIF** | Onboard kamera |
| **8** | `CAM_D2 (Y4)` | **OV5640** | **AKTIF** | Onboard kamera |
| **9** | `CAM_D1 (Y3)` | **OV5640** | **AKTIF** | Onboard kamera |
| **10** | `CAM_D3 (Y5)` | **OV5640** | **AKTIF** | Onboard kamera |
| **11** | `CAM_D0 (Y2)` | **OV5640** | **AKTIF** | Onboard kamera |
| **12** | `CAM_D4 (Y6)` | **OV5640** | **AKTIF** | Onboard kamera |
| **13** | `CAM_PCLK` | **OV5640** | **AKTIF** | Onboard kamera |
| **14** | `UART1_RX` | GPS (Opsional) | Opsional | GPS TX → ESP RX |
| **15** | `CAM_XCLK` | **OV5640** | **AKTIF** | Onboard kamera 20 MHz |
| **16** | `CAM_D7 (Y9)` | **OV5640** | **AKTIF** | Onboard kamera |
| **17** | `CAM_D6 (Y8)` | **OV5640** | **AKTIF** | Onboard kamera |
| **18** | `CAM_D5 (Y7)` | **OV5640** | **AKTIF** | Onboard kamera |
| **19** | `USB_D-` | USB Serial/JTAG | Reserved | Flashing & monitor USB-OTG |
| **20** | `USB_D+` | USB Serial/JTAG | Reserved | Flashing & monitor USB-OTG |
| **21** | `AUX_I2C_SCL` | OLED 1.3" / INA219 / RTC | Auto-Detect | Bus I2C1 terpisah dari kamera (`SCL` OLED) |
| **22–25** | *(Tidak ada pin)* | Internal | Unavailable | Tidak keluar di modul WROOM-1 |
| **26–32** | `SPI_FLASH` | 16 MiB Flash | **HARD RESERVED** | Jangan pernah dipakai |
| **33–37** | `OPI_PSRAM` | 8 MiB Octal PSRAM | **HARD RESERVED** | Jangan pernah dipakai |
| **38** | `SDMMC_CMD` | MicroSD Onboard | Disabled | Nonaktif selama GPIO40 = I2S_SCK |
| **39** | `SDMMC_CLK` | MicroSD Onboard | Disabled | Nonaktif selama GPIO40 = I2S_SCK |
| **40** | `I2S0_SCK` | **INMP441** | **AKTIF** | Bit clock 3.072 MHz (kosongkan slot SD!) |
| **41** | `I2S0_WS` | **INMP441** | **AKTIF** | Word select 48 kHz |
| **42** | **FREE / SPARE** | Cadangan | **BEBAS** | Alternatif `I2S0_SCK` jika MicroSD diaktifkan |
| **43** | `UART0_TX` | Debug Console | Reserved | USB-UART bridge |
| **44** | `UART0_RX` | Debug Console | Reserved | USB-UART bridge |
| **45** | `VDD_SPI` Strap | System | **CRITICAL STRAP** | **Jangan pull HIGH saat boot!** |
| **46** | Boot Log Strap | System | Strapping | Biarkan kosong |
| **47** | `AUX_I2C_SDA` | OLED 1.3" / INA219 / RTC | Auto-Detect | Bus I2C1 terpisah dari kamera (`SDA` OLED) |
| **48** | `RGB_LED` | Status LED | Opsional | WS2812 onboard (verifikasi PCB) |

---

## 6. Tabel Partisi 16 MiB Flash & Anggaran Penyimpanan Offline 31 Hari

Partisi ESP-IDF ([`partitions.csv`](partitions.csv)) dirancang penuh untuk **16 MiB Flash**:

| Nama Partisi | Offset | Ukuran | Fungsi |
| :--- | :---: | :---: | :--- |
| `nvs` | `0x9000` | 24 KiB | Konfigurasi Wi-Fi, MQTT, sync cursor |
| `otadata` | `0xF000` | 8 KiB | Seleksi slot OTA |
| `phy_init` | `0x11000` | 4 KiB | Kalibrasi RF Wi-Fi |
| `cal_nvs` | `0x12000` | 56 KiB | Profil kalibrasi akustik (CRC32, terisolasi dari log) |
| `ota_0` | `0x20000` | **4 MiB** | Firmware utama (`suara_esp32s3.bin` ≈ 1.59 MiB, 62% kosong) |
| `ota_1` | `0x420000` | **4 MiB** | Slot OTA cadangan / rollback |
| `storage` | `0x820000` | **7 MiB** | Penyimpanan lokal persisten (SPIFFS/LittleFS) untuk riwayat pengukuran |
| `models` | `0xF20000` | **896 KiB** | Model TinyML INT8 (`SUARA-AVNet-Tiny V7` FlatBuffer) |

### Verifikasi Kapasitas Penyimpanan Lokal 31 Hari Tanpa Internet

- Jumlah interval 1-menit selama **31 hari** = $31 \times 24 \times 60 = \mathbf{44.640\text{ record}}$.
- Pada sketch Arduino IDE (`SUARA_ESP32S3_V7`, record biner CRC32 kompak **96 byte** mencakup `seq`, `timestamp`, `LAeq`, `LCeq`, `LZeq`, `LAFmax`, `LCpeak`, hitungan 4 kelas kendaraan `motorcycle/car/truck/heavy_vehicle`, probabilitas audio, daya INA219, dan flag kualitas):
  $$44.640 \times 96\text{ B} = 4.285.440\text{ B} \approx \mathbf{4,09\text{ MiB}}$$
- Dengan partisi penyimpanan **7 MiB** (ESP-IDF `storage`) atau **9.9 MiB** (Arduino IDE `16M Flash (3MB APP / 9.9MB FATFS/LittleFS)`), kapasitas mampu menampung **>50 hari** (ESP-IDF) hingga **>70 hari** (Arduino IDE) data 1-menit secara lokal tanpa internet, dengan sinkronisasi tanpa duplikasi berbasis `seq` monotonik + `CRC32`.

---

## 7. Prosedur Pemasangan Kamera OV5640 & Pengesetan Barang (Step-by-Step)

Bagian ini adalah panduan praktis merakit dan mengeset perangkat keras SUARA V7 dari nol hingga siap dinyalakan.

### 7.1 Prosedur Pemasangan Kamera OV5640 (Konektor FFC 24-Pin)

> **PERINGATAN**: **Jangan pernah memasang atau mencabut pita kamera saat board masih menyala (hot-plug)!** Cabut kabel USB dan sumber daya terlebih dahulu agar sensor OV5640 tidak rusak permanen.

1. **Matikan Daya Total**: Pastikan kabel USB-C dan baterai/power supply sudah terlepas dari ESP32-S3 N16R8 CAM.
2. **Buka Pengunci Konektor FFC**:
   - Temukan soket FFC 24-pin kamera di papan ESP32-S3-CAM.
   - Angkat/geser tuas pengunci plastik hitam (*flip-latch* atau *slide-latch*) perlahan dengan kuku atau pinset plastik sampai terbuka (jangan dipaksa patah).
3. **Cek Arah Pita FFC OV5640**:
   - Pastikan **pin kontak logam (emas/tembaga)** di ujung pita fleksibel menghadap **ke arah papan PCB / bawah** (sesuai tipe konektor *bottom-contact* pada board ESP-0100 — cocokkan dengan jalur pin di dalam soket).
   - Pastikan modul lensa menghadap ke luar/depan sesuai dudukan casing.
4. **Masukkan Pita & Kunci Rapat**:
   - Masukkan pita FFC lurus ke dalam soket sampai garis batas putih/biru mentok rata kiri-kanan (tidak miring).
   - Tekan kembali tuas pengunci hitam hingga mengunci rapat. Tarik sangat pelan untuk memastikan pita tidak longgar.
5. **Finishing Lensa & Posisi**:
   - Lepaskan stiker pelindung bening di permukaan lensa OV5640.
   - Arahkan pita kamera agar **tidak menempel** pada kabel mikrofon INMP441 maupun antena PCB Wi-Fi.
   - Jika memakai casing/tiang pantau lalu lintas, posisikan kamera miring sedikit ke bawah menghadap lajur kendaraan dengan pencahayaan tidak menghadap langsung matahari.

---

### 7.2 Urutan Pengesetan Barang Lengkap (Dari Nol Sampai Jalan)

Ikuti urutan ini agar bebas korslet dan langsung terdeteksi:

1. **Siapkan Board ESP32-S3 WROOM N16R8 CAM**:
   - Pastikan **slot MicroSD dalam keadaan KOSONG** (wajib, karena pin `GPIO40` dipakai `INMP441 SCK`).
   - Pastikan tidak ada kabel/jumper terhubung ke `GPIO26–37` (Flash/PSRAM) dan `GPIO45` (strapping 3.3 V).
2. **Pasang Kamera OV5640**:
   - Ikuti langkah 7.1 di atas dalam kondisi daya mati.
3. **Pasang Mikrofon Digital INMP441**:
   - Sambung `VDD → 3.3 V`, `GND → GND`, `SCK → GPIO40`, `WS → GPIO41`, `SD → GPIO1`, `L/R → GND`.
   - Pasang **resistor pull-down 100 kΩ** antara pin `SD (GPIO1)` dan `GND`.
   - Tambahkan kapasitor decoupling **100 nF + 10 µF** di dekat pin `VDD–GND` INMP441.
   - Jaga panjang kabel INMP441 **≤ 15–20 cm** dan pilin bersama GND.
4. **Pasang OLED 1.3" 128×64 I2C (4-Pin)**:
   - Sambung `VCC → 3.3 V`, `GND → GND`, `SDA → GPIO47`, `SCL → GPIO21`.
   - Saat menyala, OLED otomatis menampilkan: **Baris atas** = `LAeq (dBA)` + `Dominant Freq (Hz)`, **Tengah** = **Grafik Batang 22-Band 1/3-Oktaf (63 Hz – 8 kHz)** real-time, **Bawah** = **Live Soundwave**.
5. **Pasang Modul Opsional (Jika Ada)**:
   - **INA219 (`0x40`) / DS3231 RTC (`0x68`)**: paralelkan `SDA → GPIO47`, `SCL → GPIO21`, `VCC → 3.3 V`, `GND → GND`.
   - **GPS NEO-6M/7M**: `TX GPS → GPIO14`, `RX GPS → GPIO2`, `GND → GND`.
6. **Cek Kontinuitas & Power-On**:
   - Ukur dengan multimeter bahwa tidak ada *short* antara `3.3 V` dan `GND`.
   - Colok kabel USB data ke port USB-C ESP32-S3, upload firmware (Arduino IDE `SUARA_ESP32S3_V7.ino` atau ESP-IDF `flash.ps1`).
   - Buka Serial Monitor `115200 baud`, ketik `selftest` dan pastikan:
     - `PSRAM   : OK (OPI)`
     - `INMP441 : OK`
     - `OV5640  : OK`
     - `OLED1.3 : DETECTED (0x3C)`
     - `Storage : OK (cap >31 days)`
   - Buka Wi-Fi `SUARA-ESP32S3` (password `suara1234`) → browser `http://192.168.4.1` (dan download CSV pengukuran via `http://192.168.4.1/api/history.csv`).
