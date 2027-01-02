<div align="center">

# SONOMETRI (TA2627.01.022)
### Autonomous 3-Node Environmental Noise Monitoring, 31-Band IEC 61260-1 DSP, & Rp 0 Forever Alert Platform

[![Live Dashboard](https://img.shields.io/badge/Dashboard-sonometri.vercel.app-0054a6.svg?style=for-the-badge&logo=vercel&logoColor=white)](https://sonometri.vercel.app/)
[![Hardware](https://img.shields.io/badge/MCU-ESP32--S3%20N16R8-ef4444.svg?style=for-the-badge&logo=espressif&logoColor=white)](SONOMETRI/howto.md)
[![Standards](https://img.shields.io/badge/DSP-IEC%2061672%20%2B%20IEC%2061260--1-10b981.svg?style=for-the-badge)](SONOMETRI/SONOMETRI_FINAL/)
[![Database](https://img.shields.io/badge/Cloud%20DB-Neon%20PostgreSQL%2016-38bdf8.svg?style=for-the-badge&logo=postgresql&logoColor=white)](ESP32/web/)
[![Alerts](https://img.shields.io/badge/Alerts-Rp%200%20Forever%20(ntfy%20%2B%20TG%20%2B%20WA)-f59e0b.svg?style=for-the-badge)](ESP32/web/README.md)

[Live Dashboard](https://sonometri.vercel.app/) - [Panduan Flash 3 Node (Arduino & VS Code)](SONOMETRI/howto.md) - [Dokumentasi Web & Alert Backend](ESP32/web/README.md) - [Log Audit Teknikal (`william.md`)](william.md) - [B200 Traffic CV & 3D Showcase](#modul-pendukung-repository)

</div>

---

## Ringkasan Sistem SONOMETRI

**SONOMETRI (`TA2627.01.022`)** adalah sistem pemantauan kebisingan lingkungan otonom berbasis **3 node edge ESP32-S3-WROOM-1-N16R8** yang melakukan komputasi akustik penuh di perangkat (*on-edge*), sinkronisasi waktu UTC presisi (`:00`), penyimpanan lokal tahan mati listrik (`16 - 17 hari` di LittleFS CRC32), pelacakan lokasi & anti-pencurian (*Dual-Coordinate Geofence*), serta pengiriman notifikasi real-time **Rp 0 selamanya** ke banyak HP secara bersamaan.

### Identitas Node SONOMETRI (Universal 1 Firmware untuk 3 Node)

| Nama Node | Cloud `device_id` | `source_mode` | Label Alert | Peran Lapangan |
| :--- | :--- | :--- | :--- | :--- |
| **SONOMETRI Node-1** | `sonometri-esp32s3-01` | `1_esp32s3` | `SONOMETRI Node-1 (sonometri-esp32s3-01)` | Titik Pantau 1 (mis. Labtek VIII / Koridor) |
| **SONOMETRI Node-2** | `sonometri-esp32s3-02` *(alias DB: `sonometri-rpi4-01`)* | `2_esp32s3` | `SONOMETRI Node-2 (sonometri-esp32s3-02)` | Titik Pantau 2 (mis. Gerbang / Jalan Utama) |
| **SONOMETRI Node-3** | `sonometri-esp32s3-03` | `3_esp32s3` | `SONOMETRI Node-3 (sonometri-esp32s3-03)` | Titik Pantau 3 (mis. Zona Pemukiman / Taman) |

---

## Diagram Blok Arsitektur End-to-End & Backend SONOMETRI

Diagram berikut menggambarkan seluruh aliran data dari mikrofon MEMS di 3 node lapangan hingga database Neon PostgreSQL, dashboard web publik, dan sistem alert multi-kanal Rp 0 selamanya.

```mermaid
flowchart TB
    subgraph L1["1. EDGE LAYER - 3 Node SONOMETRI (ESP32-S3-WROOM-1-N16R8)"]
        direction LR
        N1["SONOMETRI Node-1\nsonometri-esp32s3-01\nINMP441 + OLED SH1106"]
        N2["SONOMETRI Node-2\nsonometri-esp32s3-02\nINMP441 + OLED SH1106"]
        N3["SONOMETRI Node-3\nsonometri-esp32s3-03\nINMP441 + OLED SH1106"]
    end

    DSP["ON-EDGE DSP & STORAGE (Core 1 + Core 0)\n48 kHz I2S - IEC 61672 A/Z - 31 Band (20 Hz - 20 kHz) - Concept C - LittleFS 16 Hari"]

    subgraph L2["2. INGEST & DECISION LAYER - Vercel Serverless"]
        direction LR
        ING["INGEST & GEOFENCE API\nPOST /api/ingest\nGET & POST /api/location\n(Wi-Fi BSSID + GPS + Anchor)"]
        ENG["MESIN ALERT TERPADU\nlib/alerts.js + /api/alerts\nNoise 75/72 dBA + Anti-Theft\n(Bearer SONOMETRI_ALERT_KEY)"]
        ING -->|"Trigger Evaluasi"| ENG
    end

    subgraph L3["3. STORAGE LAYER - Neon PostgreSQL 16 (Permanen)"]
        direction LR
        DB_D[("DATA & LOKASI\n1. suara_readings\n2. suara_live_spectrum\n3. suara_wifi_anchors")]
        DB_Q[("STATE & ANTREAN ALERT\n4. suara_alert_cursor\n5. suara_alert_queue")]
    end

    subgraph L4["4. SERVING & DISPATCH LAYER"]
        direction LR
        SERVE["READ, CACHE & EXPORT API\nGET /api/history (L1/L2 Cache)\nGET /api/export.csv (46 Kolom)\nGET /api/metrics (Grafana)"]
        DISP["MULTI-ADAPTER DISPATCHER\nFan-Out Paralel Rp 0 Selamanya\n(Serverless + Worker Pull)"]
    end

    subgraph L5["5. PENGGUNA & PENERIMA NOTIFIKASI"]
        direction LR
        WEB["WEB DASHBOARD & ANALITIK\nhttps://sonometri.vercel.app\nTab SLM + DATA Zero-Scroll\nPeta Geofence + CSV Excel"]
        NTFY["UTAMA AKTIF: ntfy.sh Push\nRp 0 Selamanya - Open Source\nAndroid / iOS / Web Multi-HP\nTap -> Buka Dashboard"]
        OPT["OPSIONAL / BACKUP\nTelegram Bot (Rp 0)\nOpenWA PR #3 (Grup WA)\nCallMeBot WA"]
    end

    L1 --> DSP
    DSP -->|"HTTPS JSON (60s + Live 10s + BSSID)"| ING
    ING -->|"Simpan Rekap & Anchor"| DB_D
    ENG -->|"Simpan Cursor & Antrean"| DB_Q
    DB_D -->|"Query & Cache Shield"| SERVE
    DB_Q -->|"Antrean Pending"| DISP
    SERVE -->|"JSON / CSV / Prometheus"| WEB
    DISP -->|"Push Real-Time"| NTFY
    DISP -.->|"Fan-Out / Cloud Pull"| OPT

    classDef edge fill:#e8f1fb,stroke:#0054a6,stroke-width:2px,color:#0f172a
    classDef api fill:#eef2ff,stroke:#1b2a6b,stroke-width:2px,color:#0f172a
    classDef db fill:#ecfeff,stroke:#0891b2,stroke-width:2px,color:#0f172a
    classDef active fill:#ecfdf5,stroke:#059669,stroke-width:2.5px,color:#064e3b
    classDef opt fill:#fffbeb,stroke:#d97706,stroke-width:1.5px,stroke-dasharray: 4 3,color:#78350f

    class N1,N2,N3,DSP edge
    class ING,ENG,SERVE,DISP api
    class DB_D,DB_Q db
    class WEB,NTFY active
    class OPT opt
```

### Alur Detail Mesin Alert Hysteresis & Anti-Theft Geofence

```mermaid
flowchart TB
    RX["Paket Telemetri Masuk\nPOST /api/ingest (60s + Wi-Fi BSSID)"]

    subgraph P1["Jalur A - Deteksi Kebisingan (NOISE_HIGH)"]
        direction TB
        N_CHK["Evaluasi LAeq vs Ambang 75 dBA"]
        N_TRIG["LAeq minimal 75 dBA\ndan belum aktif -> Picu NOISE_HIGH"]
        N_RST["LAeq turun ke 72 dBA\n-> Reset Hysteresis (Anti-Spam)"]
        N_CHK --> N_TRIG
        N_CHK -.-> N_RST
    end

    subgraph P2["Jalur B - Deteksi Anti-Theft (THEFT_MOVED / TAMPER)"]
        direction TB
        T_GEO["Resolusi Posisi Live\nGPS u-blox -> Wi-Fi WPS -> IP"]
        T_CHK["Bandingkan vs Anchor Terkunci\n(Filter Anti-False-Alarm IP Kasar)"]
        T_TRIG["Keluar Radius Geofence\natau Shock 105 dB + Offline\n-> Picu ALERT (Cooldown 15m)"]
        T_GEO --> T_CHK --> T_TRIG
    end

    Q[("Catat ke Neon PostgreSQL\nsuara_alert_queue")]
    OUT["Dispatch Paralel Real-Time\nntfy.sh Multi-HP (Aktif) + Adapter Opsional"]

    RX --> N_CHK
    RX --> T_GEO
    N_TRIG --> Q
    T_TRIG --> Q
    Q --> OUT

    classDef inNode fill:#e8f1fb,stroke:#0054a6,stroke-width:2px,color:#0f172a
    classDef proc fill:#eef2ff,stroke:#1b2a6b,stroke-width:1.8px,color:#0f172a
    classDef alert fill:#fef2f2,stroke:#dc2626,stroke-width:2px,color:#7f1d1d
    classDef db fill:#ecfeff,stroke:#0891b2,stroke-width:2px,color:#0f172a
    classDef ok fill:#ecfdf5,stroke:#059669,stroke-width:2.5px,color:#064e3b

    class RX inNode
    class N_CHK,N_RST,T_GEO,T_CHK proc
    class N_TRIG,T_TRIG alert
    class Q db
    class OUT ok
```

---

## Ringkasan API Backend & Keamanan

Seluruh backend serverless berjalan di folder [`ESP32/web/`](ESP32/web/) dan di-deploy otomatis ke **`https://sonometri.vercel.app`**.

| Endpoint | Method | Akses & Proteksi | Fungsi Utama |
| :--- | :--- | :--- | :--- |
| `/api/ingest` | `POST` | Opsional `INGEST_API_KEY` | Menerima data 60s / live 10s dari Node-1/2/3, resolusi geo Wi-Fi BSSID, insert Neon, dan memicu mesin alert. |
| `/api/history` | `GET` | Publik (Edge Cached 5s - 60s) | Mengambil ringkasan KPI, grafik 24H, spektrum 31-band atomik (`oct31`), dan profil diurnal. |
| `/api/location` | `GET`, `POST` | Publik / Konfigurasi Anchor | Membaca lokasi `Auto` vs `Anchor` + status Anti-Theft (`SAFE`, `ALERT_MOVED`, `ALERT_TAMPER`, `OFFLINE`, `UNARMED`). |
| `/api/alerts` | `GET`, `POST` | `GET status` publik (tanpa rahasia); `claim` / `finish` / `test` wajib `Bearer SONOMETRI_ALERT_KEY` | Status kanal aktif, antrean alert terbaru, pull worker OpenWA PR #3, dan uji kirim notifikasi ke HP. |
| `/api/export.csv` | `GET` | Publik | Unduh data permanen CSV 46 kolom Excel-native (`YYYY-MM-DD HH:MM:00`, `20 Hz - 20 kHz`, profil Konsep C). |
| `/api/metrics` | `GET` | Publik | Metrik format Prometheus untuk Grafana dan halaman inspektor paket live. |

### Prinsip Keamanan & Keberlanjutan
1. **Zero Hardcoded Secrets di Git**: Seluruh kredensial (`DATABASE_URL`, `NTFY_TOPIC`, `SONOMETRI_ALERT_KEY`, token Telegram/OpenWA) disimpan **hanya** sebagai **Encrypted Secret** di Vercel Production Environment Variables. Tidak ada nomor HP pribadi atau kunci API yang ditulis ke repository publik.
2. **Isolasi Token Admin Alert (`SONOMETRI_ALERT_KEY`)**: Endpoint `POST /api/alerts` (`test`, `finish`) dan `GET /api/alerts?action=claim` dikunci dengan perbandingan *constant-time* (`timingSafeEqual(sha256)`), terpisah dari jalur `/api/ingest` agar 3 node ESP32 tetap bisa mengirim data tanpa perlu re-flash saat token alert dirotasi.
3. **Arsitektur Anti Vendor-Lock-In (Rp 0 Selamanya)**: Kanal utama memakai **`ntfy.sh`** (open-source Apache 2.0 / GPLv2, gratis selamanya tanpa kartu kredit, bisa *self-host* cukup ubah 1 env `NTFY_URL`), dilengkapi antrean persisten Neon + adapter paralel untuk Telegram Bot, OpenWA PR #3, dan CallMeBot.

---

## Aktivasi Notifikasi ke HP dalam 15 Detik (Multi-Orang, Rp 0 Selamanya)

1. Pasang aplikasi **`ntfy`** (gratis, resmi open-source) di **Google Play Store** (Android) atau **App Store** (iOS), atau buka `https://ntfy.sh/app` di browser.
2. Tekan tombol **`+`** (*Subscribe to topic*), lalu masukkan topik privat **`SONOMETRI`** yang tersimpan di Vercel Secret `NTFY_TOPIC` (bagikan hanya kepada anggota tim SONOMETRI).
3. Selesai. Setiap kali salah satu dari 3 node melewati ambang kebisingan (`>= 75 dBA`) atau keluar dari geofence Anti-Theft, **semua HP yang subscribe langsung berbunyi serentak** dalam `< 1 detik`, dan mengetuk notifikasi langsung membuka `https://sonometri.vercel.app/`.

---

## Hardware Wiring Ringkas (ESP32-S3-WROOM-1-N16R8)

| Subsistem | Komponen | Pin ESP32-S3 | Keterangan |
| :--- | :--- | :--- | :--- |
| **Mikrofon Digital** | INMP441 MEMS I2S | `SCK=40`, `WS=41`, `SD=1`, `VDD=3.3V` | 48 kHz / 24-bit GDMA, auto-deteksi slot `L`/`R` |
| **Display Lokal** | OLED 1.3" SH1106 I2C | `SDA=47`, `SCL=21`, `VCC=3.3V` | Mode Low-EMI (`0x81, 0x06`), refresh sinkron per 10s |
| **Sensor Daya (Opsional)** | INA219 I2C (`0x40`) | `SDA=47`, `SCL=21` | Pemantauan tegangan dan arus baterai 10 Ah |
| **GPS Hardware (Opsional)** | u-blox NEO-6M / M8N | `RX=14`, `TX=2` (`9600 baud`) | NMEA `$GxGGA`/`$GxRMC` untuk akurasi Anti-Theft `< 10 m` |

Panduan pemrograman lengkap end-to-end untuk **Node-1, Node-2, dan Node-3** (baik via **Arduino IDE 2.x** maupun **VS Code 1-Klik**) tersedia di [`SONOMETRI/howto.md`](SONOMETRI/howto.md).

---

## Quickstart Lokal & Pengujian Otomatis

```powershell
# 1. Jalankan unit test backend alert (Cloud Multi-Adapter + OpenWA PR #3)
node --test ESP32/tests/web/test_cloud_alerts.mjs ESP32/tests/web/test_openwa_alerts.mjs

# 2. Jalankan preview dashboard & bridge SQLite lokal
cd ESP32/web
node local-server.mjs
```

Buka `http://localhost:3000/` di browser. Lihat [`ESP32/web/README.md`](ESP32/web/README.md) untuk konfigurasi lengkap Telegram Bot dan worker WhatsApp Grup OpenWA (PR #3).

---

## Modul Pendukung Repository

Repository ini juga menyimpan modul riset pendamping yang tetap terpelihara utuh:

- **B200 Traffic Monitoring & Sound Classification**: Deteksi kendaraan berbasis YOLO11n + ByteTrack dan klasifikasi audio YAMNet - [Streamlit App](https://b200-traffic-wlmoi.streamlit.app/) - [Annotated Replay](https://wlmoi.vercel.app/projects/b200/replay.html) - [Traffic CV Docs](B200/Traffic-CV/README.md) - [Audio Classifier Docs](B200/Traffic-CV/audio/README.md).
- **Interactive 3D Digital Twin Showcase**: Visualisasi WebGL Three.js untuk eksplorasi mekanik dan aliran sinyal 31-band - [`B200/Traffic-CV/showcase/index.html`](B200/Traffic-CV/showcase/index.html).
- **Legacy / Raspberry Pi Reference Suite (`New_Software/`)**: Suite Python modular dengan 75 regression test (`cd New_Software && python tools/verify.py`) dan baseline verifikasi historis.

---

<div align="center">

**SONOMETRI (TA2627.01.022) - Institut Teknologi Bandung (STEI ITB)**  
*Autonomous Edge Acoustic Sensing - Verified End-to-End from Microphone to Cloud.*

</div>
