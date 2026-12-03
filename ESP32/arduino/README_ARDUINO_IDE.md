# Panduan Arduino IDE Ready — SUARA V7 (ESP32-S3 WROOM N16R8 CAM)

Folder [`SUARA_ESP32S3_V7/`](SUARA_ESP32S3_V7/) adalah sketch **Arduino IDE yang siap langsung di-compile dan di-upload** ke **ESP32-S3-WROOM-1-N16R8 CAM (SKU ESP-0100)** tanpa perlu menginstal library eksternal tambahan (100% menggunakan library bawaan core `esp32` by Espressif Systems v3.x).

---

## 1. Prasyarat Arduino IDE

1. **Arduino IDE 2.x** (sudah terinstal di `C:\Program Files\Arduino IDE`).
2. **Board Core**: `esp32` by **Espressif Systems** versi **3.x** (terverifikasi pada `esp32:esp32 3.3.12`).
   - Jika belum ada, tambahkan URL berikut di `File -> Preferences -> Additional Boards Manager URLs`:
     `https://espressif.github.io/arduino-esp32/package_esp32_index.json`

---

## 2. Pengaturan Wajib Menu `Tools` di Arduino IDE

Buka file [`SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino`](SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino), lalu atur menu **Tools** persis seperti tabel berikut:

| Pengaturan Menu `Tools` | Nilai Wajib | Alasan |
| :--- | :--- | :--- |
| **Board** | `ESP32S3 Dev Module` | Target MCU ESP32-S3 |
| **USB CDC On Boot** | `Enabled` | Agar Serial Monitor tampil lewat port USB-OTG |
| **CPU Frequency** | `240MHz (WiFi)` | Performa maksimal DSP 48 kHz + Vision/AI |
| **Flash Mode** | `QIO 80MHz` | Modul N16R8 menggunakan QIO Flash 16 MiB |
| **Flash Size** | `16MB (128Mb)` | Kapasitas penuh 16 MiB |
| **Partition Scheme** | `16M Flash (3MB APP/9.9MB FATFS)` | Menyediakan partisi lokal besar untuk penyimpanan **>31 hari** |
| **PSRAM** | `OPI PSRAM` | **WAJIB OPI** (Octal PSRAM 8 MiB pada modul N16R8!) |
| **Upload Speed** | `921600` *(atau `460800` jika kabel panjang)* | Upload cepat & stabil |
| **Port** | `COMx` (sesuai ESP32-S3 Anda) | Pilih port COM yang muncul saat USB dicolok |

---

## 3. Cara Upload (2 Pilihan)

### Pilihan A — Langsung dari GUI Arduino IDE
1. Buka `ESP32\arduino\SUARA_ESP32S3_V7\SUARA_ESP32S3_V7.ino`.
2. Pastikan pengaturan menu `Tools` sesuai tabel di atas.
3. Klik tombol **Upload** (`Ctrl+U`).
4. Buka **Serial Monitor** (`115200 baud`), lalu ketik `selftest` atau `pins`.

### Pilihan B — 1-Klik via PowerShell (`compile_arduino.ps1`)
```powershell
# Hanya compile / verifikasi build:
.\compile_arduino.ps1

# Compile dan langsung upload ke ESP32-S3 (ganti COM5 sesuai port Anda):
.\compile_arduino.ps1 -Upload -Port COM5
```

---

## 4. Fitur yang Langsung Aktif Setelah Upload

- **Akustik IEC 61672-1 (Core 1, 48 kHz)**: Membaca INMP441 (`SCK=40, WS=41, SD=1`) dan menghitung `LAeq`, `LCeq`, `LZeq`, `LAFmax`, `LCpeak` dengan koefisien biquad SOS terverifikasi.
- **Kamera OV5640 + SUARA-AVNet-Tiny V7 (Core 0)**: Capture grayscale PSRAM + deteksi kendaraan 4 kelas (`motorcycle`, `car`, `truck`, `heavy_vehicle`) + estimasi rekonstruksi LAeq selektif.
- **Penyimpanan Lokal 31 Hari (LittleFS)**: Record biner CRC32 96 byte/menit (`44.640 record = 4,09 MiB` untuk 31 hari) + endpoint sinkronisasi tanpa duplikasi (`/api/sync` & `/api/ack`).
- **Auto-Detect OLED 1.3" 128×64 (SH1106/SSD1306), INA219 & RTC**: Otomatis tampil di OLED (`0x3C`/`0x3D`) dan membaca daya INA219 (`0x40`) jika dipasang di Aux I2C (`SDA=GPIO47`, `SCL=GPIO21`, `VCC=3.3 V`, `GND=GND`) — tanpa perlu install library tambahan.
- **Web Dashboard Offline**: Sambungkan ke Wi-Fi `SUARA-ESP32S3` (password `suara1234`), buka `http://192.168.4.1`.
