# HOW TO - Panduan Lengkap Memprogram & Menjalankan SONOMETRI B200 (Node-1, Node-2, & Node-3)

Dokumen ini adalah panduan **end-to-end dari nol sampai semua 3 node langsung jalan**, lengkap untuk **Arduino IDE 2.x** maupun **VS Code (Terminal 1-Klik / Ekstensi Arduino)**. Satu firmware universal (`SONOMETRI_FINAL`) dipakai untuk **Node-1, Node-2, dan Node-3** tanpa perlu mengubah kode sumber dan **tanpa perlu menginstal library tambahan apa pun**.

---

## 1. Struktur Folder Firmware Final (Universal 3 Node)

Semua file berikut berada di dalam satu folder yang **tidak boleh dipisah**:

```text
SONOMETRI/
|-- howto.md                             <- Panduan lengkap end-to-end ini
|-- README.md                            <- Ringkasan rilis final SONOMETRI B200
|-- PANDUAN_LENGKAP_SONOMETRI_B200.pdf   <- Dokumentasi teknis lengkap
|-- upload_sonometri.ps1                 <- Skrip 1-klik compile & upload (support -FlashOnly ~15 detik)
`-- SONOMETRI_FINAL/                     <- FOLDER SKETCH SIAP BUKA DI ARDUINO IDE / VS CODE
    |-- SONOMETRI_FINAL.ino              <- Sketch utama (dilengkapi komentar [FLOWCHART 0..3])
    |-- acoustic_dsp.h                   <- DSP 48 kHz, HPF Orde-5 (toggle), IEC 61672 A/Z, L10/L90/LAFmax, Concept C
    |-- calibration_layers.h             <- Layer1po (-25.58 dB), kEnableHpfOrder5 (false), Layer2 31 pita (20 Hz - 20 kHz)
    |-- oct31_coeffs_gen.h               <- Koefisien filterbank 31 pita 1/3-oktaf Orde-6
    |-- oct31_filterbank.h               <- Filterbank 31 pita multi-rate IEC 61260-1 Kelas 1
    |-- oled_display.h                   <- Driver OLED 1.3" SH1106 / 0.96" SSD1306 (tanpa library luar)
    |-- pin_config.h                     <- Peta pin GPIO bebas konflik ESP32-S3 N16R8
    |-- sonometri_minute.h               <- Struktur & format CSV 46 kolom Excel-native (YYYY-MM-DD HH:MM:00)
    |-- utc_minute_gate.h                <- Penyelaras batas menit UTC eksak (:00)
    |-- storage_31d.h                    <- Penyimpanan LittleFS CRC32 + clearLocal()
    |-- tinyml_classifier.h              <- Modul TinyML opsional (default OFF, diganti Concept C Zero-Heat)
    |-- avnet_v7.h                       <- Modul pendukung audio-visual V7 (nonaktif di mode audio-only)
    |-- sonometri_web.h                  <- Halaman status ringkas `/sonometri`
    `-- web_ui.h                         <- Web Dashboard lokal penuh `/`
```

> **Penting:** Nama folder `SONOMETRI_FINAL/` harus sama persis dengan nama file `SONOMETRI_FINAL.ino` agar Arduino IDE dan `arduino-cli` otomatis mengkompilasi seluruh 13 file `.h`.

---

## 2. Wiring Hardware & Mitigasi EMI (ESP32-S3-WROOM-1-N16R8)

| Modul | Pin Modul | Pin ESP32-S3 | Keterangan |
| :--- | :--- | :--- | :--- |
| **Mikrofon INMP441** | `VDD` / `GND` / `L/R` | `3.3V` / `GND` / `VDD` atau `GND` | Auto-deteksi slot `L` atau `R` aktif di firmware (disarankan `L/R = VDD` atau `GND`, jangan dibiarkan mengambang) |
| **Mikrofon INMP441** | `SCK` / `WS` / `SD` | `GPIO40` / `GPIO41` / `GPIO1` | Disarankan resistor pull-down `100 kOhm` pada `SD` (`GPIO1`) ke `GND` |
| **OLED 1.3" SH1106** | `VCC` / `GND` / `SDA` / `SCL` | `3.3V` / `GND` / `GPIO47` / `GPIO21` | Auto-deteksi `0x3C`/`0x3D`. Jika memakai `0.96" SSD1306`, ubah `kOledUseSsd1306 = true` di `SONOMETRI_FINAL.ino` |
| **INA219 (Opsional)** | `VCC` / `GND` / `SDA` / `SCL` | `3.3V` / `GND` / `GPIO47` / `GPIO21` | Paralel di bus Aux I2C (`0x40`), auto-deteksi tegangan baterai |
| **GPS u-blox (Opsional)** | `TX` / `RX` | `GPIO14` (ESP RX) / `GPIO2` (ESP TX) | UART1 `9600` baud, parser NMEA `$GxGGA`/`$GxRMC` |
| **Tombol Mode** | `BOOT` (bawaan board) | `GPIO0` | Tekan singkat untuk toggle TinyML ON/OFF (default OFF = Concept C) |

> **Tips Mitigasi EMI OLED (`315 Hz`):** Karena OLED SH1106 memiliki *charge-pump* internal yang dapat membocorkan ripple `~315 Hz` pada rel `3.3V` bersama, tarik kabel power `3.3V` & `GND` INMP441 terpisah langsung ke pin ESP32-S3 (star-power). Pada PCB / rakitan permanen, pasang filter RC **`100 Ohm` atau `220 Ohm` seri + `47 uF` sampai `100 uF` ke GND** tepat di kaki `VDD` INMP441 (jangan pakai `1 kOhm` karena drop tegangan terlalu besar untuk arus `1.4 mA` INMP441).

---

## 3. Metode 1: Program End-to-End via Arduino IDE 2.x (Untuk Node-1, Node-2, & Node-3)

### Langkah 3.1 - Instalasi ESP32 Core (Cukup 1 Kali di PC Baru)
1. Instal **Arduino IDE 2.x** dari `https://www.arduino.cc/en/software`.
2. Buka **`File` -> `Preferences`**, lalu masukkan URL berikut pada **`Additional boards manager URLs`**:
   ```text
   https://espressif.github.io/arduino-esp32/package_esp32_index.json
   ```
3. Buka **`Tools` -> `Board` -> `Boards Manager...`**, cari **`esp32`**, instal **`esp32 by Espressif Systems`** versi **3.x** (terverifikasi pada **`3.3.12`**).
4. **Tidak perlu instal library tambahan apa pun** di Library Manager.

### Langkah 3.2 - Pengaturan Wajib Menu `Tools`
Buka file **`SONOMETRI/SONOMETRI_FINAL/SONOMETRI_FINAL.ino`**, lalu atur menu **`Tools`** persis seperti tabel berikut:

| Menu `Tools` | Nilai Wajib | Catatan |
| :--- | :--- | :--- |
| **Board** | `ESP32S3 Dev Module` | Target MCU ESP32-S3 N16R8 |
| **USB Mode** | `Hardware CDC and JTAG` | Mode USB standar |
| **USB CDC On Boot** | `Disabled` (port UART CH343/CP2102) atau `Enabled` (port USB-OTG native) | Default `Disabled` untuk port UART (`COM11` / `COM13`) |
| **CPU Frequency** | `240MHz (WiFi)` | Wajib `240 MHz` |
| **Flash Mode** | `QIO 80MHz` | Mode QIO 16 MiB |
| **Flash Size** | `16MB (128Mb)` | Flash 16 MiB penuh |
| **Partition Scheme** | `16M Flash (3MB APP/9.9MB FATFS)` | Menyediakan partisi LittleFS `9.87 MiB` |
| **PSRAM** | `OPI PSRAM` | **WAJIB OPI** (salah pilih menyebabkan bootloop) |
| **Upload Speed** | `921600` (turunkan ke `460800` jika gagal) | Kecepatan flashing |
| **Port** | `COMx` (mis. `COM11` untuk Node-1, `COM13` untuk Node-2) | Pilih COM port board yang sedang dicolok |

### Langkah 3.3 - Upload & Provisioning Identitas Node-1, Node-2, dan Node-3
Ulangi langkah cepat berikut untuk masing-masing ESP32-S3 (hanya 1 firmware yang sama untuk ketiganya):

1. Colok **1 board** ke USB, pilih **`Port`** yang muncul, lalu klik **Upload (`Ctrl+U`)** hingga muncul `Hard resetting via RTS pin...`.
2. Buka **`Tools` -> `Serial Monitor`**, set **`115200 baud`** dan **`Newline`**.
3. Ketik perintah sesuai board yang sedang dicolok:

   - **Untuk Node-1:**
     ```text
     node Node-1
     wifi NamaWiFiKamu|PasswordWiFiKamu
     loc Labtek VIII ITB
     ```
   - **Untuk Node-2:**
     ```text
     node Node-2
     wifi NamaWiFiKamu|PasswordWiFiKamu
     loc Gerbang Depan ITB
     ```
   - **Untuk Node-3:**
     ```text
     node Node-3
     wifi NamaWiFiKamu|PasswordWiFiKamu
     loc Taman Sari
     ```
4. Cek status dengan mengetik `ip` dan `status`, lalu (opsional) bersihkan data uji lama di memori lokal node lewat browser:
   ```text
   http://<IP_NODE>/api/storage/wipe
   ```
   *(Menghapus file lokal LittleFS di ESP32-S3 saja; Wi-Fi, `node_id`, dan database Neon Cloud tidak tersentuh.)*

---

## 4. Metode 2: Program Langsung dari VS Code (Paling Cepat untuk 3 Node!)

Anda bisa mengedit, compile, upload, dan memantau Serial Monitor langsung dari **VS Code** tanpa membuka Arduino IDE.

### Cara 2A - Via Terminal Terintegrasi VS Code (`upload_sonometri.ps1`) [Direkomendasikan]
1. Buka folder repository `NoiseMonitoring` di **VS Code**.
2. Buka Terminal VS Code (`Ctrl + ~`), lalu masuk ke folder `SONOMETRI`:
   ```powershell
   cd SONOMETRI
   ```
3. Cek nomor COM port board yang tercolok:
   ```powershell
   Get-CimInstance Win32_PnPEntity | Where-Object { $_.Name -match "COM\d+" } | Select-Object Name
   ```
4. **Compile + Flash board pertama (Node-1)** (~2 menit):
   ```powershell
   .\upload_sonometri.ps1 -Upload -Port COM11
   ```
5. **Flash cepat board berikutnya (Node-2 & Node-3) TANPA compile ulang (~15 detik per node!)**:
   Cabut Node-1, colok Node-2 (cek COM port-nya, mis. `COM13`), lalu jalankan:
   ```powershell
   .\upload_sonometri.ps1 -Upload -FlashOnly -Port COM13
   ```
   Ulangi perintah `-FlashOnly` yang sama untuk Node-3!
6. **Serial Monitor langsung di VS Code**:
   - Instal ekstensi resmi Microsoft **`Serial Monitor`** (`ms-vscode.vscode-serial-monitor`) di VS Code Marketplace.
   - Buka tab **Serial Monitor** di panel bawah VS Code -> pilih `COMx` -> `115200 baud` -> `Start Monitoring`, lalu ketik `node Node-1` / `node Node-2` / `node Node-3` dan `wifi SSID|PASS`.

### Cara 2B - Via Ekstensi Arduino di VS Code (`Arduino Community Edition`)
1. Instal ekstensi **`Arduino Community Edition`** (`vscode-arduino.vscode-arduino-community`) di VS Code.
2. Tekan `Ctrl+Shift+P` -> pilih **`Arduino: Board Config`**, lalu samakan persis dengan tabel **Langkah 3.2** (`ESP32S3 Dev Module`, `OPI PSRAM`, `16MB`, `app3M_fat9M_16MB`, `240MHz`).
3. Tekan `Ctrl+Shift+P` -> **`Arduino: Select Serial Port`** -> pilih `COMx`.
4. Tekan `Ctrl+Alt+U` (**Arduino: Upload**) untuk langsung compile dan flash dari VS Code.

---

## 5. Tabel Pemetaan Otomatis 3 Node (Universal Firmware)

Begitu perintah `node Node-1` / `node Node-2` / `node Node-3` disimpan ke NVS, firmware otomatis mengatur:

| Identitas NVS (`node`) | Cloud `device_id` (Vercel & Neon) | `source_mode` | Jadwal Upload Setelah UTC `:00` | SoftAP Fallback (Offline) |
| :--- | :--- | :--- | :--- | :--- |
| **`Node-1`** | `sonometri-esp32s3-01` | `1_esp32s3` | **`+1 detik`** (`:01`) | `SUARA-Node-1` |
| **`Node-2`** | `sonometri-rpi4-01` | `2_esp32s3` | **`+4 detik`** (`:04`) | `SUARA-Node-2` |
| **`Node-3`** | `sonometri-esp32s3-03` | `3_esp32s3` | **`+7 detik`** (`:07`) | `SUARA-Node-3` |

*Upload bertahap (`+1s`, `+4s`, `+7s`) mencegah 3 node menembak TLS/Neon secara bersamaan.*

---

## 6. Tampilan OLED (Update Serempak per 10 Detik UTC) & Data CSV Excel

1. **Fase Awal (`HARDWARE STARTUP`)**: Satu layar terpadu dari inisialisasi hardware -> `SYNCING UTC...` -> `START :00 (XXS)...` -> `MEASURING 60S`.
2. **Siklus 3 Halaman OLED (seluruh metrik update serempak tepat di detik UTC `:00, :10, :20, :30, :40, :50`)**:
   - **`00 - 19s`**: Grafik 22-pita 1/3-Oktaf (`63 Hz` sampai `8 kHz`), skala linear **`25, 40, 55, 70, 85, 100 dB`** dengan garis titik-titik horizontal di setiap tingkat, **`dB`** paling atas, **`Hz`** di ujung kanan sumbu X (`63`, `250`, `1K`, `4K`, `8K`).
   - **`20 - 39s`**: `LAEQ dB(A)` dan `LZEQ dB(Z)` ukuran besar sama rata, Frekuensi Dominan, Baterai (jika INA219 terpasang), dan Lokasi.
   - **`40 - 59s`**: Profil Karakteristik Akustik Concept C (nol panas TinyML):
     - Banner atas: **`FREQ: TONAL <F>`** / **`FREQ: LOW FREQ NOISE`** / **`FREQ: BROADBAND`** diikuti `LZEQ - LAEQ` dan `TONE - NBR` (saat tonal) atau `DOM FREQ`.
     - Banner bawah: **`TIME: IMPULSIVE`** / **`TIME: FLUCTUATING`** / **`TIME: STEADY`** diikuti `L10 - L90` dan `LAFMAX - LAEQ`.
3. **Ekspor CSV Siap Olah Excel (31 Pita Penuh `20 Hz` sampai `20 kHz`)**:
   - Lokal ESP32-S3 (46 kolom): `http://<IP_NODE>/api/sonometri.csv`
   - Cloud Vercel (47 kolom): `https://sonometri.vercel.app/api/export?range=24h&device_id=sonometri-esp32s3-01`
   - Format `timestamp_utc` memakai **`YYYY-MM-DD HH:MM:00`** (langsung dikenali Excel sebagai DateTime asli; ubah ke WIB dengan `=A2+TIME(7,0,0)`). Seluruh angka murni `int`/`float` tanpa teks satuan.
   - Penyimpanan lokal otomatis melakukan rotasi saat LittleFS mencapai **88% penuh** (`~16` sampai `17 hari` nonstop per siklus), sehingga perekaman 24/7 tidak pernah macet.

---

## 7. Daftar Perintah Serial CLI & Endpoint HTTP Penting

| Perintah Serial (`115200`) | Endpoint HTTP (`http://<IP_NODE>...`) | Fungsi |
| :--- | :--- | :--- |
| `node Node-1` (atau `2`/`3`) | - | Set & simpan identitas node ke NVS |
| `wifi SSID\|PASS` | - | Simpan Wi-Fi utama & langsung konek |
| `wifi2 SSID\|PASS` / `wifi_eap ...` | - | Simpan Wi-Fi cadangan / WPA2-Enterprise |
| `loc NamaLokasi` / `loc clear` | - | Atur / hapus label lokasi node |
| `ip` / `status` | `/api/status`, `/api/sonometri/status` | Cek IP, sensor, akustik, dan status cloud |
| - | `/api/memory` | Telemetry live SRAM, PSRAM, Flash, stack FreeRTOS, dan daftar file |
| - | `/api/storage/wipe` | Hapus semua file lokal LittleFS (Neon & NVS tetap aman) |
| `hpf5 on` / `hpf5 off` | `/api/hpf5?enable=1` atau `0` | Toggle HPF Order-5 `14 Hz` (default `OFF`) |
| `tinyml on` / `tinyml off` | `/api/tinyml?enable=1` atau `0` | Toggle TinyML vs Concept C (default `OFF`) |
| `calshow` / `calset <dB>` | - | Lihat / atur offset kalibrasi lapangan |
| `micdiag` / `i2sraw` / `i2cscan` | `/api/sim?mode=off\|tone1k\|lfn\|impulsive` | Diagnostik hardware & sinyal uji on-demand (default `off`) |

---

## 8. Troubleshooting Cepat

- **COM port tidak muncul**: Pastikan kabel USB adalah **kabel data** (bukan kabel charge). Jika perlu masuk bootloader manual: tahan **`BOOT`**, tekan lepas **`RST`**, lalu lepas **`BOOT`**.
- **ESP32 bootloop**: Pastikan **`PSRAM = OPI PSRAM`** dan **`Partition Scheme = 16M Flash (3MB APP/9.9MB FATFS)`**.
- **OLED gelap**: Cek `SDA = GPIO47`, `SCL = GPIO21`, `VCC = 3.3V`, `GND = GND`, jalankan `i2cscan` atau `oled reinit` di Serial Monitor.
- **Mikrofon membaca nol terus (`mic_signal: false`)**: Cek solderan/jumper `SCK = GPIO40`, `WS = GPIO41`, `SD = GPIO1`, `VDD = 3.3V`, `GND = GND`, `L/R = VDD/GND`, lalu cek via `i2sraw` atau `micscan`.
- **Excel Indonesia (regional koma) menggabung kolom**: Buka lewat menu **`Data` -> `From Text/CSV`** lalu pilih Delimiter **`Comma`**, sehingga tanda titik desimal `.` dan `YYYY-MM-DD HH:MM:00` otomatis dikenali sebagai angka & DateTime asli.
