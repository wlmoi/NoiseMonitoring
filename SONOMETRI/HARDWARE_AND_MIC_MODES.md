# SONOMETRI — Audit Hardware, Profil Mikrofon (0 m / 1 m / 10 m), Wiring & Baseboard

Dokumen ini mengaudit pinout `ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100)`, menyelesaikan konflik dokumentasi pada baseline (tanpa mengubah folder `ESP32/`), merancang antarmuka mikrofon `MIC-0M`, `MIC-1M`, dan `MIC-10M` dalam satu arsitektur node ESP32-S3 tunggal (tanpa ESP32/SBC kedua), serta menyediakan prosedur pengecekan baseboard 38-pin secara aman dalam kondisi mati daya.

> [!WARNING]
> **Aturan Keselamatan Listrik Wajib:**
> 1. **JANGAN** memasukkan `5 V` ke pin GPIO ESP32-S3 atau ke modul `INMP441` (batas absolut `3.3 V`).
> 2. **JANGAN** memasukkan microSD ke slot onboard saat menggunakan wiring V7 lama (`SCK = GPIO40`) karena `GPIO40` dipakai oleh `SD_D0`.
> 3. **JANGAN** memberi daya ke baseboard 38-pin kandidat sebelum uji kontinuitas daya mati lulus 100%.

---

## 1. Penyelesaian Konflik Baseline & Audit Penuh GPIO ESP32-S3 (SKU ESP-0100)

Audit baseline menemukan inkonsistensi di dalam folder read-only `ESP32/`:
- **Konflik yang ditemukan**: `ESP32/docs/HARDWARE_BRINGUP.md` (baris 7, 13–15, 39–40) mencantumkan wiring lama `SCK=GPIO41, WS=GPIO1, SD=GPIO42`, sedangkan firmware yang benar-benar aktif & diuji (`ESP32/arduino/SUARA_ESP32S3_V7/pin_config.h`, `ESP32/pinplanning.md`, `ESP32/components/board_config/include/board_config.h`) memakai **`SCK=GPIO40, WS=GPIO41, SD=GPIO1`**.
- **Keputusan SONOMETRI**: Sumber kebenaran adalah kode V7 aktif + `static_assert` di [`sonometri_pins.h`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/firmware/SONOMETRI_V1/sonometri_pins.h). Folder `ESP32/` **tidak diubah**.

### 1.1 Tabel Alokasi GPIO Lengkap (Dua Profil Build Terverifikasi Compile-Time)

| GPIO | Domain / Sistem | Profil A (`SDMMC=0`, Baseline V7) | Profil B (`SDMMC=1`, PROVISIONAL) | Status Bukti | Catatan Keselamatan |
|---|---|---|---|---|---|
| `GPIO0` | Strapping (Boot) | Bebas (Tombol BOOT) | Bebas (Tombol BOOT) | FAKTA (ESP32-S3 DS) | Dilarang jadi output aktif saat boot |
| `GPIO1` | INMP441 I²S0 | `I2S_SD` (DOUT) | `I2S_SD` (DOUT) | FAKTA (V7 teruji) | Wajib pull-down eksternal `100 kΩ` ke GND |
| `GPIO2` | GNSS UART1 (opsional) | `GPS_TX` | `GPS_TX` | ASUMSI REVERSIBEL | Nonaktif default (`SONOMETRI_ENABLE_GNSS=0`) |
| `GPIO3` | Strapping (JTAG) | Bebas | Bebas | FAKTA (ESP32-S3 DS) | Diblokir oleh `isStrappingPin()` |
| `GPIO4, 5` | OV5640 SCCB | `SIOD (4)`, `SIOC (5)` | `SIOD (4)`, `SIOC (5)` | PROVISIONAL (ESP-0100) | Jangan gabung dengan OLED/INA219 |
| `GPIO6, 7` | OV5640 Sync | `VSYNC (6)`, `HREF (7)` | `VSYNC (6)`, `HREF (7)` | PROVISIONAL (ESP-0100) | Dipertahankan sesuai V7 |
| `GPIO8–13` | OV5640 Data/PCLK | `D2=8, D1=9, D3=10, D0=11, D4=12, PCLK=13` | Sama | PROVISIONAL (ESP-0100) | Dipertahankan sesuai V7 |
| `GPIO14` | GNSS UART1 (opsional) | `GPS_RX` | `GPS_RX` | ASUMSI REVERSIBEL | 3.3 V UART level only |
| `GPIO15–18` | OV5640 XCLK/D5–7 | `XCLK=15, D7=16, D6=17, D5=18` | Sama | PROVISIONAL (ESP-0100) | Dipertahankan sesuai V7 |
| `GPIO19, 20` | USB Native CDC | `USB D- (19)`, `USB D+ (20)` | Sama | FAKTA (ESP32-S3 DS) | Hard-reserved (`isReservedUsbOrUart0`) |
| `GPIO21, 47` | AUX I²C Terisolasi | `SCL=21`, `SDA=47` | `SCL=21`, `SDA=47` | FAKTA (V7 OLED teruji) | OLED 1.3" (`0x3C/0x3D`), INA219 (`0x40`), RTC (`0x68`) |
| `GPIO26–32` | Flash 16 MiB QIO | Hard-reserved | Hard-reserved | FAKTA (N16R8 DS) | Dilarang digunakan; dijaga `static_assert` |
| `GPIO33–37` | PSRAM 8 MiB OPI | Hard-reserved | Hard-reserved | FAKTA (N16R8 DS) | Dilarang digunakan; dijaga `static_assert` |
| `GPIO38` | MicroSD Onboard | Tidak aktif | `SDMMC_CMD` | PROVISIONAL (ESP-0100) | Wajib cek kontinuitas slot PCB (daya mati) |
| `GPIO39` | MicroSD Onboard | Tidak aktif | `SDMMC_CLK` | PROVISIONAL (ESP-0100) | Wajib cek kontinuitas slot PCB (daya mati) |
| `GPIO40` | **KONFLIK YANG DISELESAIKAN** | **`I2S_SCK` (V7 aktif)** | **`SDMMC_D0` (MicroSD)** | **FAKTA V7 vs PROVISIONAL SD** | **Tidak pernah aktif bersamaan!** Dijaga `static_assert` |
| `GPIO41` | INMP441 I²S0 | `I2S_WS` (LRCLK) | `I2S_WS` (LRCLK) | FAKTA (V7 teruji) | Tetap di kedua profil |
| `GPIO42` | INMP441 (Varian SD) | Bebas | **`I2S_SCK` (dipindah)** | **PROVISIONAL** | Hanya `SCK` dipindah saat `SDMMC=1` (cek bebas dari JTAG/header dulu) |
| `GPIO43, 44` | UART0 Debug | `TX0 (43)`, `RX0 (44)` | Sama | FAKTA (ESP32-S3 DS) | Hard-reserved |
| `GPIO45, 46` | Strapping | Bebas | Bebas | FAKTA (ESP32-S3 DS) | Diblokir oleh `isStrappingPin()` |
| `GPIO48` | Status LED | RGB onboard (nonaktif) | RGB onboard (nonaktif) | PROVISIONAL | Opsional indikator |

---

## 2. Pengujian Periferal AUX I²C, GNSS, dan Koeksistensi Daya

Untuk setiap periferal eksternal, laporan verifikasi bench wajib memisahkan **4 tingkat pembuktian**:
1. **Alamat terdeteksi**: ACK pada I²C scan (`0x3C/0x3D` OLED, `0x40` INA219, `0x68` DS3231 RTC).
2. **Driver aktif**: Inisialisasi register sukses tanpa NACK/timeout pada `400 kHz` (atau `100 kHz` bila kabel > 15 cm).
3. **Nilai valid**: OLED menampilkan karakter terbaca (bukan korup/geser kolom SH1106 vs SSD1306); INA219 membaca tegangan bus `4.75–5.25 V` & arus masuk akal; RTC membaca epoch >= `1700000000` dengan baterai koin sehat; GNSS mengeluarkan kalimat NMEA RMC valid fix.
4. **Fungsi end-to-end koeksistensi**: Diuji bersama saat **INMP441 + Wi-Fi SoftAP/STA + OV5640 + microSD** aktif serentak:
   - Periksa rail `3.3 V` dengan multimeter/osiloskop: drop puncak tidak boleh turun di bawah `3.10 V` (risiko brownout / noise lantai pada INMP441).
   - Pull-up I²C: pastikan total paralel resistor pull-up pada `SDA=47, SCL=21` berada di rentang `2.2 kΩ – 4.7 kΩ` ke `3.3 V` (jangan tarik ke `5 V`).
   - Common ground: seluruh periferal (`INMP441`, OLED, INA219, RTC, GNSS, adapter diferensial) wajib berbagi jalur `GND` impedansi rendah.

---

## 3. Arsitektur 3 Profil Mikrofon (`MIC-0M`, `MIC-1M`, `MIC-10M`) — Satu ESP32-S3 Tunggal

**Prinsip Produk**: Tidak ada ESP32 kedua atau SBC pada kepala mikrofon. Satu rancangan kepala eksternal (`INMP441` + transceiver diferensial + LDO lokal) melayani `MIC-1M` dan `MIC-10M`.

### 3.1 Ringkasan Profil & Status Validasi

| Profil | Konfigurasi Fisik | Tautan Sinyal | Catu Kepala | Label NVS | Status Uji |
|---|---|---|---|---|---|
| **`MIC-0M`** | INMP441 terpasang langsung di dalam casing (kabel ≤ 10 cm, single-ended) | I²S langsung (`SCK`, `WS`, `SD` + pull-down `100 kΩ`) | `3.3 V` + RC/LC decoupling (`10 µF + 100 nF`) | `MIC-0M` | Baseline V7 jalan; uji 10 s SONOMETRI **BELUM DIUJI** di board |
| **`MIC-1M`** | Kepala eksternal 1 m, kabel STP Cat5e/Cat6 | Diferensial RS-422/LVDS (`3 pair`: `SCK±`, `WS±`, `SD±`) | `5 V` via pair ke-4 → LDO `3.3 V` low-noise lokal di kepala | `MIC-1M` | Rancangan & timing budget selesai; hardware **BELUM DIUJI** |
| **`MIC-10M`** | Kepala eksternal 10 m, kabel STP Cat5e/Cat6 (rancangan kepala **sama** dengan `MIC-1M`) | Diferensial RS-422/LVDS (`3 pair` + terminasi `100 Ω`) | `5 V` via pair ke-4 → LDO `3.3 V` low-noise lokal di kepala | `MIC-10M` | **BELUM DIUJI** (wajib uji pola bit & timing aktual!) |

> [!IMPORTANT]
> **Mengapa I²S single-ended GPIO TIDAK boleh diasumsikan andal pada 10 m:**
> Pada `Fs = 48 kHz` stereo 32-bit, frekuensi clock bit adalah:
> $$f_{\text{BCLK}} = 48\,000 \times 64 = 3.072\text{ MHz} \quad (T_{\text{BCLK}} = 325.52\text{ ns},\; T_{\text{half}} = 162.76\text{ ns})$$
> Driver GPIO CMOS single-ended menghadapi kapasitansi kabel `~500–800 pF` (10 m), pantulan saluran tanpa terminasi, ground bounce, serta interferensi EMI yang memicu bit-slip/pop audio masif. Oleh karena itu `MIC-1M` dan `MIC-10M` menggunakan jalur **diferensial penuh** mengacu pada **Analog Devices AN-1177** (LVDS) dan **NXP UM11732** (I²S bus).

### 3.2 Arah Sinyal, Pemilihan IC & Terminasi (Head Tunggal `MIC-1M` / `MIC-10M`)

- **Pemisahan Single-Ended ↔ Diferensial**:
  - **Sisi Node (di dalam casing utama, dekat ESP32-S3)**:
    - `BCLK (SCK)` keluar: ESP32-S3 → **TX Diferensial** (`SN65LVDS31` / `DS90LV031A` atau `AM26LV31` 3.3 V RS-422) → Pair 1 (`BCLK+ / BCLK-`).
    - `WS (LRCLK)` keluar: ESP32-S3 → **TX Diferensial** → Pair 2 (`WS+ / WS-`).
    - `SD (DOUT)` balik: Pair 3 (`SD+ / SD-`) → resistor terminasi **`100 Ω` (`0.1% / 1%`)** di ujung penerima → **RX Diferensial** (`SN65LVDS32` / `DS90LV032A` atau `AM26LV32`) → `GPIO1` ESP32-S3 (+ `100 kΩ` pull-down).
  - **Sisi Kepala Mikrofon (di ujung kabel 1 m / 10 m)**:
    - Pair 1 (`BCLK±`) & Pair 2 (`WS±`) → resistor terminasi **`100 Ω`** masing-masing di ujung penerima → **RX Diferensial** → pin `SCK` & `WS` `INMP441`.
    - Pin `SD` `INMP441` (+ `100 kΩ` pull-down lokal) → **TX Diferensial** → Pair 3 (`SD+ / SD-`) kembali ke node.
    - Pin `L/R` `INMP441` diikat ke `GND` lokal (Left channel, sesuai V7).
    - **Catu Kepala**: Pair 4 membawa `5 V` + `GND` (kabel STP 24 AWG, resistansi loop 10 m ≈ `1.7 Ω`; pada arus kepala ~`25 mA`, jatuh tegangan hanya `~42 mV`) masuk ke **LDO 3.3 V low-noise** (mis. `AP2112K-3.3` / `MCP1700-3302E`) + kapasitor decoupling `10 µF + 100 nF` + ferrite bead tepat di kaki `VDD` INMP441. Shield kabel dibumikan di **satu ujung saja** (sisi node utama) untuk mencegah ground loop.
  - **Konektor**: Konektor tahan cuaca berulir (`GX16-8` / `M12 8-pin` atau `RJ45` industrial bergasket dalam cable gland) dengan strain relief mekanik.

### 3.3 Anggaran Waktu Pulang-Pergi (Round-Trip Timing Budget @ 10 m)

Pada I²S Philips standard (`f_BCLK = 3.072 MHz`, `T_BCLK = 325.5 ns`):
- `INMP441` menggeser `SD` pada tepi jatuh `SCK` (falling edge), sedangkan ESP32-S3 mencuplik `SD` pada tepi naik `SCK` (rising edge) — margin setengah siklus nominal = **`162.8 ns`**.
- **Anggaran tunda pulang-pergi pada kabel 10 m** (kecepatan propagasi kabel Cat5e/6 `v ≈ 0.66c ≈ 5.05 ns/m`):

| Komponen Tunda (Round-Trip `SCK` keluar → `INMP441` → `SD` balik) | Tipikal | Worst-Case | Sumber |
|---|---|---|---|
| TX diferensial node (`BCLK` keluar, LVDS `SN65LVDS31`) | `2.5 ns` | `5.0 ns` | Datasheet LVDS |
| Propagasi kabel keluar `10 m` (`5.05 ns/m`) | `50.5 ns` | `55.0 ns` | Cat5e/Cat6 STP |
| RX diferensial kepala (`BCLK` masuk, `SN65LVDS32`) | `3.5 ns` | `6.0 ns` | Datasheet LVDS |
| Output delay `INMP441` (`t_DD` setelah falling `SCK`) | `18.0 ns` | `40.0 ns` | TDK INMP441 DS |
| TX diferensial kepala (`SD` keluar) | `2.5 ns` | `5.0 ns` | Datasheet LVDS |
| Propagasi kabel balik `10 m` | `50.5 ns` | `55.0 ns` | Cat5e/Cat6 STP |
| RX diferensial node (`SD` masuk) | `3.5 ns` | `6.0 ns` | Datasheet LVDS |
| Intra-pair + inter-pair skew (`Cat5e/6` max `45 ns/100m`) | `2.0 ns` | `5.0 ns` | TIA-568 |
| Setup time input `I2S_DIN` ESP32-S3 | `5.0 ns` | `10.0 ns` | ESP32-S3 TRM |
| **Total tunda pulang-pergi (`t_RT`)** | **`138.0 ns`** | **`187.0 ns`** | — |

> [!WARNING]
> **Temuan Kritis Timing 10 m (`PROVISIONAL / WAJIB UJI OSILOSKOP`)**:
> Pada worst-case (`187.0 ns`), `t_RT` dapat melewati setengah siklus `162.8 ns`! Solusi rekayasa eksplisit bila terjadi pergeseran fase saat uji bench `MIC-10M`:
> 1. Gunakan kabel Cat6 low-skew (`NVP ≥ 0.72` → propagasi `4.6 ns/m`, memangkas ~`18 ns`), **atau**
> 2. Atur fase sampling penerima I²S (`bclk_inv = true` pada profil khusus `MIC-10M` setelah diverifikasi dengan osiloskop & pola bit).
> 3. **Protokol Verifikasi Wajib `MIC-0M / 1M / 10M`**: Uji dengan sumber nada acuan (`1 kHz`, `2.5 kHz`, `5 kHz`), pantau `clips`, nilai `MSB/LSB`, dan bandingkan terhadap SLM acuan terkalibrasi. Beri label `mic_profile` dan `cal_profile` per sesi di NVS. **Status `MIC-10M` saat ini: `BELUM DIUJI`.**

---

## 4. Audit Baseboard 38-Pin Kandidat (Prosedur Tanpa Daya)

Baseboard 38-pin kandidat (Shopee `product/14439227/41950131001`, varian `280010181120`) **TIDAK BOLEH** dianggap cocok hanya karena sama-sama memiliki 38 pin (19×2). Board ESP32-S3-CAM / Freenove / DevKitC-1 memiliki variasi lebar baris (`25.4 mm` vs `27.94 mm`) dan penomoran pin `5V/3V3/GND` yang berbeda!

### 4.1 Daftar Periksa Wajib (Daya MATI / Multimeter Mode Kontinuitas)
1. **Jumlah pad & geometri fisik**: Pastikan tepat **19 pin kiri + 19 pin kanan = 38 pin**, pitch antar-pin **`2.54 mm`**, dan ukur jarak antar-baris (`row spacing`) board ESP32-S3 CAM milik pengguna cocok pas tanpa menekuk header.
2. **Orientasi USB / Antena**: Pastikan arah konektor USB-C / antena sesuai tanda silkscreen pada baseboard sebelum memasukkan modul.
3. **Pemetaan Rel Daya (`5V`, `3V3`, `GND`)**: Dengan board **BELUM terpasang** dan daya **MATI**, ukur kontinuitas setiap pin `5V`, `3V3`, dan `GND` pada soket baseboard terhadap header ekspansi dan output regulator onboard baseboard. Pastikan **ZERO short** antara `5V`–`3V3`, `5V`–`GND`, dan `3V3`–`GND`.
4. **Regulator & Back-feed USB**: Pastikan saat catu eksternal masuk ke jack/terminal baseboard, tidak ada `5 V` liar yang terhubung ke pin `3.3 V` atau GPIO, dan tidak terjadi konflik back-feed saat USB-C laptop dicolokkan untuk debug.
5. **Jalur Aman Cadangan (Fallback)**: Jika hasil cek kontinuitas menunjukkan ketidakcocokan urutan pin atau lebar baris, **JANGAN memberi daya ke baseboard**. Gunakan sambungan langsung aman menggunakan **female dupont / header PCB protoboard (perfboard)** yang disolder langsung ke pin `3V3`, `GND`, `GPIO1`, `GPIO41`, `GPIO40/42`, `GPIO47`, `GPIO21` sesuai tabel §1.1.
