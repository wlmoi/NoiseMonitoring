# Pin Planning Raspberry Pi 4 — SONOMETRI Node 2 (`sonometri-rpi4-01` / `2_rpi4`)

**Platform:** Raspberry Pi 4 Model B (ARM Cortex-A72 Quad-Core, Raspberry Pi OS Bookworm 64-bit / Kernel 6.6+)  
**Identitas Cloud:** `device_id = "sonometri-rpi4-01"`, `source_mode = "2_rpi4"`  
**Endpoint Cloud:** `https://sonometri.vercel.app/api/ingest`  
**Kompatibilitas:** 100% paritas fitur & DSP IEC 61672-1 Kelas 1 dengan Node 1 (`ESP32-S3 / 1_esp32s3`)

---

## 1. Pilihan Metodologi Audio Terbaik untuk Raspberry Pi 4 (Riset 2026)

| Metodologi Input Audio | Cara Kerja | Kelebihan | Kekurangan | Rekomendasi |
| :--- | :--- | :--- | :--- | :--- |
| **1. Hardware I2S Native (`dtoverlay=googlevoicehat-soundcard`) + INMP441** | BCM2711 hardware PCM I2S langsung membaca INMP441 24-bit @ `48 kHz` lewat kernel driver bawaan Raspberry Pi OS Bookworm (tanpa kompilasi DKMS!). | **Zero USB bridge, zero ESP32 tambahan, sensor & sensitivitas `-26 dBFS @ 94 dB SPL` identik 1:1 dengan Node 1 ESP32-S3**, latensi rendah, tidak rusak saat update kernel. | Wajib kabel pendek (`<= 15–20 cm`) dan resistor pull-down `100 kΩ` pada `SD -> GND`. | **UTAMA (Aktif Default)** |
| **2. USB Microphone / USB Audio Interface (ALSA `plughw`)** | Plug-and-play lewat port USB 2.0/3.0 RPi4 (`arecord -l`). | Tidak perlu menyolder pin GPIO; kabel bisa panjang. | Sensitivitas tiap mic USB berbeda (butuh `--cal-offset` terhadap SLM kalibrator). | **Fallback Otomatis (`--input auto` / `--input usb`)** |
| **3. Legacy Adafruit `snd-i2smic-rpi` DKMS** | Kompilasi modul kernel pihak ketiga. | Populer di Raspberry Pi OS Buster/Bullseye lama. | Sering gagal compile di kernel 6.6+ Bookworm/Trixie. | **TIDAK DISARANKAN** |
| **4. ESP32-S3 -> USB Serial -> RPi4 (`Software/` lama)** | Streaming `24 KB/125 ms` lewat UART USB. | Arsitektur TA lama. | Boros hardware (2 komputer), rawan kabel putus & sync drop. | **DIGANTIKAN OLEH METODE #1** |

---

## 2. Tabel Pin Planning Lengkap 40-Pin GPIO Raspberry Pi 4 (Zero-Conflict)

Seluruh pin di bawah sudah diverifikasi bebas bentrok antara **I2S0 (PCM Audio)**, **I2C1 (OLED & Sensor Bantu)**, **UART0 (Opsional GPS/Modem 4G)**, dan **SPI0 (Cadangan)**:

| Subsistem / Modul | Sinyal Modul | Pin Fisik RPi4 | BCM GPIO | Fungsi Hardware RPi4 | Keterangan Listrik & Integritas Sinyal | Status |
| :--- | :--- | :---: | :---: | :--- | :--- | :--- |
| **INMP441 (Mic I2S)** | **`VDD`** | **Pin 1** | `3V3` | Power `3.3V` | **WAJIB `3.3V` (JANGAN sambung ke `5V` Pin 2/4 — langsung rusak!)** | **Aktif** |
| **INMP441 (Mic I2S)** | **`GND`** | **Pin 39** *(atau Pin 6)* | `GND` | Ground | Ground bersama pendek dengan kabel sinyal I2S | **Aktif** |
| **INMP441 (Mic I2S)** | **`L/R`** | **Pin 39** *(ke `GND`)* | `GND` | Channel Select | `GND` = Kanal Kiri (Left); `3.3V` = Kanal Kanan (Right). Software otomatis mendeteksi kanal aktif. | **Aktif** |
| **INMP441 (Mic I2S)** | **`SCK`** (BCLK) | **Pin 12** | **`GPIO18`** | `PCM_CLK` (`3.072 MHz`) | Clock bit I2S (`48 kHz × 32 bit × 2 ch`). Terukur `~1.6 V DC` di multimeter saat aktif. | **Aktif** |
| **INMP441 (Mic I2S)** | **`WS`** (LRCLK) | **Pin 35** | **`GPIO19`** | `PCM_FS` (`48 kHz`) | Word Select / Frame Sync. Terukur `~1.6 V DC` saat aktif. | **Aktif** |
| **INMP441 (Mic I2S)** | **`SD`** (DOUT) | **Pin 38** | **`GPIO20`** | `PCM_DIN` (24-bit Data) | **WAJIB pasang resistor pull-down `100 kΩ` dari `GPIO20 (Pin 38)` ke `GND (Pin 39)`** untuk mencegah floating white noise! | **Aktif** |
| **OLED 1.3" SH1106** | **`VCC`** | **Pin 17** | `3V3` | Power `3.3V` | Catu daya OLED 1.3 inci (`0x3C`) | Opsional (Auto-detect) |
| **OLED 1.3" SH1106** | **`GND`** | **Pin 9** | `GND` | Ground | Ground I2C | Opsional (Auto-detect) |
| **OLED 1.3" SH1106** | **`SDA`** | **Pin 3** | **`GPIO2`** | `I2C1_SDA` (`400 kHz`) | Bus I2C utama (berbagi aman dengan INA219 `0x40`, DS3231 `0x68`, BME280 `0x76`) | Opsional (Auto-detect) |
| **OLED 1.3" SH1106** | **`SCL`** | **Pin 5** | **`GPIO3`** | `I2C1_SCL` (`400 kHz`) | Clock I2C utama; 100% terpisah dari I2S (`GPIO18/19/20`) | Opsional (Auto-detect) |
| **GPS / Modem 4G** | `RXD` / `TXD` | **Pin 8 / Pin 10** | `GPIO14` / `GPIO15` | `UART0_TXD` / `RXD` | Opsional untuk modul GNSS `NEO-M8N` atau Modem `SIM7600G-H` (tanpa bentrok I2S/I2C) | Cadangan |
| **Catu Daya RPi4** | `USB-C 5V` | **Port USB-C** | `5V 3A` | Power In | **Wajib adaptor `5V 3A` (15 W)** agar RPi4 tidak *undervoltage throttling* atau reboot | **Aktif** |

> **Peringatan Pin Terlarang:**
> - **JANGAN** sambungkan `VDD` INMP441 ke **Pin 2** atau **Pin 4 (`5V`)** — tegangan maksimum INMP441 adalah `3.6V`.
> - **JANGAN** gunakan **GPIO21 (Pin 40 — `PCM_DOUT`)** untuk hal lain saat overlay `googlevoicehat-soundcard` aktif (dipakai sebagai pin output I2S oleh driver).
> - **JANGAN** gunakan **Pin 27/28 (`ID_SD / ID_SC`)** karena khusus EEPROM HAT Raspberry Pi.

---

## 3. Diagram Visual Header 40-Pin Raspberry Pi 4 (Posisi Pengkabelan)

```text
                       Raspberry Pi 4 (40-Pin Header — Tampak Atas)
                    ===================================================
  [INMP441 VDD]  3V3 ( 1) [O] [O] ( 2) 5V
  [OLED SDA]   GPIO2 ( 3) [O] [O] ( 4) 5V
  [OLED SCL]   GPIO3 ( 5) [O] [O] ( 6) GND
               GPIO4 ( 7) [O] [O] ( 8) GPIO14  [Opsional GPS/Modem TX]
  [OLED GND]     GND ( 9) [O] [O] (10) GPIO15  [Opsional GPS/Modem RX]
              GPIO17 (11) [O] [O] (12) GPIO18  <=== [INMP441 SCK / BCLK]
              GPIO27 (13) [O] [O] (14) GND
              GPIO22 (15) [O] [O] (16) GPIO23
  [OLED VCC]     3V3 (17) [O] [O] (18) GPIO24
              GPIO10 (19) [O] [O] (20) GND
               GPIO9 (21) [O] [O] (22) GPIO25
              GPIO11 (23) [O] [O] (24) GPIO8
                 GND (25) [O] [O] (26) GPIO7
               ID_SD (27) [X] [X] (28) ID_SC   (Reserved HAT EEPROM)
               GPIO5 (29) [O] [O] (30) GND
               GPIO6 (31) [O] [O] (32) GPIO12
              GPIO13 (33) [O] [O] (34) GND
  [INMP441 WS]GPIO19 (35) [O] [O] (36) GPIO16
              GPIO26 (37) [O] [O] (38) GPIO20  <=== [INMP441 SD + 100k ke Pin 39!]
  [INMP441 GND/L/R]  (39) [O] [X] (40) GPIO21  (Reserved I2S DOUT)
                    ===================================================
```

---

## 4. Konfigurasi Kernel Raspberry Pi OS Bookworm (`/boot/firmware/config.txt`)

Script [`setup_rpi4.sh`](setup_rpi4.sh) menambahkan baris berikut secara otomatis:
```ini
dtparam=i2s=on
dtoverlay=googlevoicehat-soundcard
dtparam=i2c_arm=on
dtparam=i2c_arm_baudrate=400000
```
*(Untuk Raspberry Pi OS Bullseye lama, file berada di `/boot/config.txt` — script otomatis mendeteksi lokasinya.)*

---

## 5. Checklist Verifikasi Hardware Cepat di Terminal RPi4

1. **Cek kartu suara I2S terbaca oleh kernel:**
   ```bash
   arecord -l
   # Harus muncul: card X: sndrpigooglevoi [snd_rpi_googlevoicehat_soundcar], device 0
   ```
2. **Uji rekam 3 detik pada `48 kHz 32-bit`:**
   ```bash
   arecord -D plughw:sndrpigooglevoi,0 -f S32_LE -r 48000 -c 2 -d 3 test_inmp441.wav
   ```
3. **Cek tegangan pada pin modul INMP441 (dengan multimeter):**
   - `VDD` -> `GND` = `3.28 – 3.33 V`
   - `SCK (Pin 12)` & `WS (Pin 35)` -> `GND` = `~1.6 V DC` saat `arecord` / `sonometri-rpi4` berjalan
   - `L/R` -> `GND` = `0.0 V`
4. **Cek OLED SH1106 (jika dipasang):**
   ```bash
   i2cdetect -y 1
   # Harus muncul alamat: 3c
   ```
5. **Cek scan Wi-Fi BSSID (untuk lokasi otomatis tanpa GPS):**
   ```bash
   nmcli -t -f BSSID,SIGNAL,CHAN,SSID dev wifi list | head -n 5
   ```
