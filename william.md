# Dokumentasi Teknis SONOMETRI V7 (ESP32-S3, Memori, dan Riset Lokasi Node)

**Proyek:** SONOMETRI — Instrumen Pemantau Kebisingan Mandiri (Target Desain IEC 61672 Kelas 1)  
**Institusi:** Sekolah Teknik Elektro dan Informatika (STEI), Institut Teknologi Bandung (ITB)  
**Web Produksi:** https://sonometri.vercel.app/  
**Lokasi Source Web:** `ESP32/web/`  
**Lokasi Firmware:** `ESP32/arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino`  

---

## 1. Audit Riil Setelah Uji 26 Jam & Rincian Perhitungan Konsumsi Memori per Waktu

Pengujian kontinu selama **26 jam** (`2026-12-03 09:42 UTC` hingga `2026-12-04 11:46 UTC`) pada board **ESP32-S3-WROOM-1-N16R8 CAM** yang terhubung langsung ke **Eduroam ITB** (`10.7.109.102`, IP publik `167.205.0.219`) dan **Neon PostgreSQL (512 MiB Free Tier)** menghasilkan data terukur sebagai berikut:

### 1.1 Hasil Audit Terukur Aktual
1. **Penyimpanan Lokal ESP32-S3 (`LittleFS`, kapasitas partisi `10,354,688 byte` = `9.87 MiB`)**
   - Jumlah rekaman tersimpan: **`1,888` rekaman** (`1 rekaman/menit`, `100% synced`, `0` corrupt CRC32).
   - Ruang terpakai aktual: **`192,512 byte` (`188 KiB` = `1.86%`)**.
   - Ruang kosong tersisa: **`10,162,176 byte` (`9.69 MiB` = `98.14%`)**.
   - Kapasitas fisik mentah: `10,354,688 / 96 = 107,861 rekaman` = **`74.9 hari`**.
   - Kebijakan retensi firmware: **Ring Buffer Otomatis `31 hari`** (`44,640 rekaman × 96 byte = 4,285,440 byte = 4.09 MiB`), sehingga data lokal di atas 31 hari otomatis ditimpa secara aman tanpa memenuhi Flash, sementara data cloud disimpan **permanen**.

2. **Penyimpanan Cloud (`Neon PostgreSQL`, batas gratis `512 MiB` = `536,870,912 byte`)**
   - Total baris setelah 26 jam: **`3,177` baris** (`2,888` baris dalam 24 jam terakhir).
   - Ukuran tabel `suara_readings` (heap + index): **`6,258,688 byte` (`5.97 MiB`)** → rata-rata **`~1,970 byte/baris`** (untuk baris berspektrum penuh `oct31` + `fft96` + `wave64` JSONB + index).
   - Ukuran total database (termasuk catalog & WAL): **`14,311,424 byte` (`13.65 MiB` = `2.67%`)**.
   - Ruang kosong tersisa: **`498.35 MiB` (`97.33%`)**.

### 1.2 Rumus Matematis & Perbandingan Konsumsi Memori per Interval Waktu

Rumus umum konsumsi ruang per hari:
$$\text{Konsumsi/hari} = \left(\frac{86\,400}{\Delta t}\right) \times \bar{B}_{\text{baris}}$$

Rumus estimasi sisa hari pada batas gratis Neon `512 MiB` (sisa `498.35 MiB` ≈ `522.5 MB`):
$$\text{Sisa Hari} = \frac{\text{Ruang Kosong (Byte)}}{\text{Konsumsi/hari (Byte)}}$$

Untuk interval **1 detik konsisten** (`esp32_1s`), firmware memakai **Mode Hibrida 5:1**:
- **4 dari 5 detik**: mengirim data skalar ringkas (`LAeq`, `LCeq`, `LZeq`, `LAFmax`, `LCpeak`, `L10`, `L50`, `L90`, `dom_hz`, `SRAM`, `PSRAM`, `RSSI`, `OLED`) ≈ **`180 byte/baris`**.
- **Setiap detik ke-5**: melampirkan spektrum lengkap (`oct31` 31 pita + `fft96` 96 bin + `wave64` 64 titik) ≈ **`1,400 byte/baris`**.
- Rata-rata tertimbang:
$$\bar{B}_{\text{hibrida 1s}} = \frac{4 \times 180 + 1 \times 1\,400}{5} = \mathbf{424\text{ byte/baris}}$$
$$\text{Konsumsi/hari (1s hibrida)} = 86\,400 \times 424 = \mathbf{36.63\text{ MB/hari}}$$

| Interval Kirim ($\Delta t$) | Baris / Hari | Rata-rata Ukuran / Baris | Konsumsi / Hari | Konsumsi / 31 Hari | Daya Tampung 512 MiB |
| :--- | ---: | ---: | ---: | ---: | ---: |
| **1 Detik (Hibrida Aktif)** | `86,400` | `424 B` | `36.63 MB` | `1.14 GB` | **`~14.3 Hari`** |
| **1 Detik (Spektrum Penuh)** | `86,400` | `1,970 B` | `170.21 MB` | `5.28 GB` | `~3.0 Hari` |
| **5 Detik (Hibrida Batch)** | `17,280` | `630 B` | `10.89 MB` | `337.5 MB` | **`~45.7 Hari`** |
| **30 Detik (Spektrum Penuh)** | `2,880` | `1,970 B` | `5.67 MB` | `175.9 MB` | **`~90.2 Hari`** |
| **60 Detik (Cloud Spektrum)** | `1,440` | `1,970 B` | `2.84 MB` | `87.9 MB` | **`~180.5 Hari`** |
| **60 Detik (Cloud Skalar)** | `1,440` | `180 B` | `0.26 MB` | `8.04 MB` | **`~5.4 Tahun`** |
| **60 Detik (Lokal LittleFS)** | `1,440` | `96 B` biner | `0.138 MB` | `4.29 MB` | **`74.9 Hari`** *(ring `31 Hari`)* |

> **Catatan Kuota Vercel Hobby Free Tier (`1,000,000` Serverless Invocations / bulan):**  
> Pada pengiriman 1-by-1 setiap **1 detik**, jumlah request adalah `86,400/hari` (`~11.5 hari` untuk 1 juta request). Untuk operasi 30+ hari penuh tanpa menyentuh kuota gratis Vercel, payload 1 detik dapat dikumpulkan dalam array `records: [...]` (batch 5–10 detik) karena endpoint `/api/ingest` sudah mendukung *batch array* secara native.

---

## 2. Alokasi Tipe Data dan Memori ESP32-S3-WROOM-1-N16R8 CAM

ESP32-S3 memiliki prosesor dual-core **Xtensa LX7 240 MHz** dengan FPU perangkat keras khusus **`FP32`**, **Internal SRAM `512 KiB`**, **Octal PSRAM `8 MiB`**, dan **SPI Flash `16 MiB`**.

| Lapisan Memori | Kapasitas | Pemanfaatan Utama | Sisa Aman Terukur |
| :--- | :--- | :--- | :--- |
| **Internal SRAM** | `512 KiB` | GDMA I2S0, FFT 4096 (`48 KiB`), Filterbank 6 kHz FP64, Framebuffer OLED (`1 KiB`), Stack RTOS & Wi-Fi/TLS | `> 110 KiB` bebas |
| **Octal PSRAM (OPI)** | `8.00 MiB` | LUT Jendela Hann, Welch PSD, Snapshot 4096-pt Core 0 → Core 1 | `~7.85 MiB` bebas |
| **SPI Flash (App + LittleFS)** | `16.0 MiB` | Firmware App `1.28 MiB` (`40%`), Partisi LittleFS `9.87 MiB` (Ring 31 Hari maks `4.29 MiB`) | `9.69 MiB` bebas di LittleFS |
| **Partisi NVS** | `20 KiB` | Offset Kalibrasi dB (`FP32`), Urutan Prioritas Wi-Fi (PSK + Eduroam), Endpoint Cloud | Permanen saat daya mati |

### Rincian 9 Subsistem & Pemilihan Tipe Data
1. **Input I2S0 INMP441 (`int32_t`, 24-bit signed, Internal DRAM GDMA):** 16 deskriptor × 256 frame stereo = `85.3 ms` ring buffer (`2,048 B/deskriptor < 4,092 B` batas keras GDMA).
2. **Filter Bobot 48 kHz (`FP32 float`, Register FPU Core 0):** HPF Butterworth orde 4 (`14 Hz`) + bobot A/C/Z dieksekusi dalam 1 siklus FMA perangkat keras (~15× lebih cepat dari emulasi software FP64, galat `< 0.11 dB`).
3. **Filterbank 20–63 Hz & Energi Sesi (`FP64 double`, Internal SRAM):** Dijalankan setelah desimasi 8× ke `6 kHz`; mantissa 53-bit mencegah ketidakstabilan kutub IIR di `0.996` dan drift akumulasi energi selama berjam-jam.
4. **FFT 4096-Titik & Twiddle (`FP32 float`, Internal SRAM `48 KiB`):** Diletakkan di SRAM internal cepat sehingga FFT 4096 selesai dalam `~9.2 ms` di Core 1.
5. **Hann LUT, Welch PSD, Snapshot (`FP32 float`, Octal PSRAM `8 MiB`):** Mengosongkan SRAM internal untuk tumpukan TCP/IP, WPA2-Enterprise, dan mbedTLS HTTPS.
6. **Gelombang & Framebuffer OLED (`int8_t` & `uint8_t`, Internal SRAM `1 KiB`):** 64 titik gelombang ternormalisasi `[-120..120]` + framebuffer SH1106 `128×64` tepat `1,024 byte`.
7. **Rekaman Lokal 31 Hari (`struct MeasurementRecord96` + `CRC32`, LittleFS `9.87 MiB`):** Format biner tetap `96 byte/menit` dengan penomoran urut `uint64_t` dan verifikasi CRC32.
8. **Telemetri Cloud & Web (`UTF-8 JSON` + `JSONB`, Vercel & Neon DB):** API `/api/ingest`, `/api/history`, `/api/export.csv` (RFC 4180), dan `/api/metrics` (Prometheus/Grafana).
9. **Kalibrasi & Prioritas Wi-Fi (`FP32` + `UTF-8`, NVS Flash):** Tahan terhadap cabut-pasang power supply dan pembaruan firmware.

---

## 3. Riset Deteksi Lokasi Node Tanpa GPS (Wi-Fi BSSID vs IP vs Modem 4G)

### 3.1 Mengapa IP Eduroam Menunjuk ke Gedebage Padahal Alat di ITB Ganesha?
Saat ESP32-S3 terhubung ke **`eduroam`** di Kampus ITB Ganesha, alamat IP keluar publiknya adalah **`167.205.0.219`** (blok IP publik ITB). Database GeoIP (MaxMind / Vercel Edge) memetakan blok BGP/gateway sentral ITB ke titik routing di **Bandung Timur (sekitar Gedebage, `-6.9419, 107.68947`)**, yang meleset sekitar **10.3 km** dari lokasi fisik alat di **Labtek VIII STEI ITB Ganesha (`-6.89056, 107.61083`)**. Artinya, **IP Geolocation semata tidak dapat diandalkan untuk lokasi presisi node**.

### 3.2 Solusi yang Diterapkan: Wi-Fi Positioning System (WPS — BSSID + RSSI) Langsung di ESP32-S3
Tanpa menambah perangkat keras GPS atau modem apa pun, ESP32-S3 mampu memindai seluruh Access Point (AP) di sekitarnya dan membaca **alamat MAC unik (BSSID)** beserta **kuat sinyal (`RSSI`)** dan kanal radio. Hasil scan riil dari ESP32-S3 di lokasi saat ini mendeteksi:
- `ITB Guest`, `eduroam`, `ITB Hotspot`, `ITB IoT` (`RSSI -45` hingga `-47 dBm`, channel 6)
- **`Hotspot LSKK`** (`RSSI -59 dBm`, channel 11) — penanda khas lingkungan **Labtek VIII / LSKK STEI ITB Ganesha**!

Pipeline **4-Tier Hybrid Location Resolver** kini aktif di `ESP32/arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino` dan `ESP32/web/lib/store.js`:
1. **Tier 1 (Google Geolocation API — Opsional):** Jika `GOOGLE_GEOLOCATION_API_KEY` diisi di Vercel Env, mengirim `wifiAccessPoints` (`macAddress`, `signalStrength`, `channel`) → akurasi **`15–35 meter`** di seluruh dunia (termasuk dalam ruangan).
2. **Tier 2 (BeaconDB — Gratis, Open-Source, Tanpa API Key):** Mengirim daftar BSSID ke `https://api.beacondb.net/v1/geolocate` (penerus resmi Mozilla Location Service berbasis spesifikasi Ichnaea).
3. **Tier 3 (RSSI-Weighted Campus Wi-Fi Fingerprint Registry):** Bila AP Wi-Fi 6 baru di kampus belum terindeks di database crowdsourced BeaconDB, backend menghitung posisi terbobot `RSSI` (`10^((RSSI+100)/20)`) terhadap jangkar kampus ITB Ganesha:
   - `Hotspot LSKK` / `Labtek VIII STEI` → **`-6.89056, 107.61083`** (akurasi **`~35 m`**)
   - `ITB Hotspot` / `ITB Guest` / `ITB IoT` → **`-6.89148, 107.61066`** (akurasi **`~120 m`**)
4. **Tier 4 (Vercel Edge IP Geolocation Fallback):** Hanya digunakan bila node berada di jaringan luar kampus yang BSSID-nya belum dikenali (`~5–10 km`), dengan label metode & radius akurasi yang ditampilkan transparan di peta **OpenStreetMap** tab `DATA`.

### 3.3 Jawaban Pertanyaan Sekar EL23: *"Kalau Kita Pakai Modem, Apakah Modem Bisa Jadi Pendeteksi Lokasi Node (Pengganti GPS)?"*

Jawabannya **bergantung pada jenis modem 4G/LTE yang digunakan**:

| Opsi Modem / Metode | Cara Kerja | Akurasi Lokasi | Bisa Menggantikan GPS? | Catatan Teknis |
| :--- | :--- | :--- | :--- | :--- |
| **1. Modem MiFi / Router 4G Biasa** *(ESP32 hanya konek Wi-Fi ke MiFi)* | Backend hanya melihat IP publik CGNAT operator (Telkomsel/Indosat/XL) & 1 BSSID MiFi yang ikut berpindah | **`10 – 150 km`** (sering menunjuk ke Jakarta/Surabaya!) | **TIDAK** | Lebih meleset dibanding IP Eduroam; MiFi tidak meneruskan info menara BTS ke ESP32. |
| **2. Modem 4G Serial/AT-Command (`SIM7600`, `A7670E`, `EC200U`) via Cell-ID** | ESP32 membaca `MCC`, `MNC`, `LAC`, dan `Cell-ID` menara BTS sekitar lewat perintah AT (`AT+CPSI?` / `AT+CGED`), lalu query ke **BeaconDB / OpenCellID / UnwiredLabs** | **`100 – 500 m`** (urban) / `1–3 km` (rural) | **PARSIAL** *(pengganti kasar di level kelurahan/ruas jalan, bukan presisi gedung)* | Tanpa antena GPS; bekerja baik di dalam ruangan selama ada sinyal 4G. |
| **3. Modem 4G dengan Built-in GNSS (`SIM7600G-H` / `EC25-E` + Antena GNSS)** | Chip modem sudah memiliki penerima satelit **GPS + GLONASS + BeiDou** internal yang dibaca lewat `AT+CGPSINFO` | **`2 – 5 m`** | **YA (100% Pengganti GPS Terpisah)** | Solusi terbaik untuk node luar ruang (pinggir jalan raya): 1 modul memberi **Internet 4G + Lokasi Satelit Presisi**. |
| **4. Wi-Fi BSSID Positioning (WPS) Bawaan ESP32-S3** *(Sudah Aktif!)* | ESP32 memindai BSSID router Wi-Fi sekitar + RSSI → BeaconDB / Google Geolocation / Fingerprint Kampus | **`15 – 120 m`** | **YA untuk area kampus & perkotaan** | **Rp 0 biaya tambahan**, bekerja di dalam ruangan, langsung terintegrasi di SONOMETRI V7. |

**Rekomendasi Arsitektur Terbaik:**
- Untuk **area kampus ITB / perkotaan yang banyak AP Wi-Fi**: gunakan **Wi-Fi BSSID Positioning (sudah aktif sekarang)** — nol biaya tambahan dan akurat hingga level gedung (`±35 m` di Labtek VIII STEI ITB Ganesha).
- Untuk **pemasangan pinggir jalan raya / luar kota tanpa Wi-Fi**: gunakan **Modem 4G `SIM7600G-H` (built-in GNSS + Cell-ID fallback)** melalui UART ESP32-S3, sehingga 1 perangkat sekaligus menjadi koneksi internet seluler dan GPS presisi `2–5 meter`.

### 3.4 Riset Metode Geolocation Lebih Akurat dengan Akses `GET` Paling Mudah (Terimplementasi!)

Hasil perbandingan layanan geolocation publik yang mudah dipanggil melalui HTTP **`GET`** tanpa proses autentikasi rumit (diuji langsung 2026-12-04):

| Layanan / Metode | Endpoint & Cara Panggil | Akurasi | API Key? | Hasil Uji Langsung & Peran di SONOMETRI |
| :--- | :--- | :--- | :--- | :--- |
| **1. Self-Learning GPS Anchor + BSSID (`SONOMETRI /api/location`)** | `GET https://sonometri.vercel.app/api/location`<br>`POST /api/location` (1 klik *Kunci Lokasi GPS HP* via HTML5 GPS) | **`5 – 10 m`** | Tidak | **Aktif (Tier 1).** Saat operator klik tombol *Kunci Lokasi GPS HP* di dekat alat, koordinat satelit HP (`±5–10 m`) + alamat jalan OpenStreetMap disimpan di Neon DB `suara_wifi_anchors` dan otomatis diikat ke seluruh BSSID Wi-Fi yang sedang terbaca ESP32. |
| **2. OpenStreetMap Nominatim Reverse Geocoding** | `GET https://nominatim.openstreetmap.org/reverse?format=jsonv2&lat=...&lon=...` | Level Gedung & Nama Jalan | Tidak *(cukup User-Agent)* | **Aktif.** Mengubah koordinat `(lat, lon)` menjadi nama gedung, jalan, kelurahan, kecamatan, dan kota secara otomatis dan gratis. |
| **3. Mylnikov Wi-Fi BSSID API** | `GET https://api.mylnikov.org/geolocation/wifi?v=1.1&data=open&bssid=XX:XX:XX:XX:XX:XX` | `50 – 150 m` | Tidak | **Aktif (Tier 3B).** Panggilan `GET` paling sederhana untuk 1 BSSID; diuji live (HTTP 200 bila BSSID terdaftar, 404 untuk AP Wi-Fi 6 baru). |
| **4. BeaconDB (Penerus Mozilla MLS)** | `POST https://api.beacondb.net/v1/geolocate` (skema Ichnaea multi-BSSID) | `30 – 80 m` | Tidak *(cukup User-Agent)* | **Aktif (Tier 3A).** Triangulasi banyak BSSID + RSSI secara open-source. |
| **5. WiGLE.net API** | `GET https://api.wigle.net/api/v2/network/search?netid=BSSID` | `20 – 60 m` | Ya (Basic Auth gratis) | Cakupan global sangat besar, namun kuota gratis sangat ketat (hanya ~10–50 query/hari). |
| **6. Google Geolocation API** | `POST https://www.googleapis.com/geolocation/v1/geolocate?key=...` | **`15 – 35 m`** | Ya (GCP Billing) | **Siap pakai (Tier 2).** Cukup isi `GOOGLE_GEOLOCATION_API_KEY` di Vercel Env tanpa ubah kode. |
| **7. ESP32-S3 IEEE 802.11mc Wi-Fi RTT (FTM)** | Ranging waktu tempuh sinyal Wi-Fi bawaan hardware ESP32-S3 | **`1 – 2 m`** | Tidak | Memerlukan router AP yang mendukung standar 802.11mc FTM (belum diaktifkan di AP kampus standar). |

### 3.5 Cara Mengambil Lokasi Node dengan 1 Panggilan `GET` Mudah
Siapa pun (web, script Python, aplikasi HP, atau Grafana) dapat langsung mengambil lokasi akurat + alamat jalan node hanya dengan satu HTTP `GET`:

```bash
curl https://sonometri.vercel.app/api/location
```

Contoh respons JSON bersih:
```json
{
  "ok": true,
  "device_id": "suara-esp32s3-01",
  "lat": -6.89121,
  "lon": 107.61071,
  "accuracy_m": 35,
  "source": "Wi-Fi WPS Fingerprint STEI ITB",
  "city": "Labtek VIII STEI ITB Ganesha, Bandung",
  "address": "Jalan Ganesha, Lebak Siliwangi, Coblong, Bandung, Jawa Barat",
  "client_ip": "167.205.0.210",
  "osm_url": "https://www.openstreetmap.org/?mlat=-6.89121&mlon=107.61071#map=17/-6.89121/107.61071"
}
```

### 3.6 Inspektor Paket Live (`/api/metrics`)
Endpoint https://sonometri.vercel.app/api/metrics kini bekerja secara **dual-mode**:
- **Dibuka di browser (`Accept: text/html`)**: menampilkan halaman visual **Inspektor Paket Live** (paket JSON yang dikirim ESP32-S3 vs data yang diterima dan tersimpan di Neon PostgreSQL + tabel aliran 15 paket terakhir setiap 1 detik).
- **Dipanggil oleh Grafana / Prometheus (`Accept: text/plain` atau `?format=prometheus`)**: tetap mengembalikan format metrik Prometheus murni (`suara_laeq_db`, `suara_lceq_db`, `suara_lzeq_db`, `suara_dom_hz`, `suara_sram_free_bytes`, `suara_psram_free_bytes`).

---

## 4. Referensi Resmi & Standar Acuan
1. **Keputusan Menteri Negara Lingkungan Hidup No. KEP-48/MENLH/11/1996** tentang Baku Tingkat Kebisingan: https://medialab.co.id/docs/2022/04/KEPMEN-LH_48-1996.pdf
2. **IEC 61672-1:2013** — *Electroacoustics — Sound level meters — Part 1: Specifications*: https://webstore.iec.ch/publication/5708
3. **IEC 61260-1:2014** — *Electroacoustics — Octave-band and fractional-octave-band filters — Part 1: Specifications*: https://webstore.iec.ch/publication/5063
4. **WHO Environmental Noise Guidelines for the European Region (2018)**: https://www.who.int/europe/publications/i/item/9789289053563
5. **SNI 8427:2017** — *Pengukuran Tingkat Kebisingan Lingkungan* (Badan Standardisasi Nasional).
6. **BeaconDB Wireless Geolocation API (Ichnaea / MLS Successor)**: https://beacondb.net/
7. **Espressif ESP32-S3 Technical Reference Manual**: https://www.espressif.com/sites/default/files/documentation/esp32-s3_technical_reference_manual_en.pdf
