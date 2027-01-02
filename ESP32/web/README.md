# SONOMETRI Web Dashboard & Cloud Backend (`ESP32/web`)

Backend serverless publik dan dashboard monitoring berbasis **Vercel Serverless Functions**, **Neon PostgreSQL 16 Permanen**, **SQLite Lokal**, **Grafana Prometheus Metrics**, serta **Mesin Alert Terpadu Rp 0 Selamanya** untuk 3 node pemantau kebisingan **SONOMETRI (`TA2627.01.022`)**.

- **Production URL**: `https://sonometri.vercel.app/`
- **Inspektor Paket Live**: `https://sonometri.vercel.app/api/metrics`
- **Status Alert Publik**: `https://sonometri.vercel.app/api/alerts`

---

## Arsitektur Backend (`ESP32/web`)

```mermaid
flowchart TB
    subgraph L1["1. EDGE - 3 Node SONOMETRI (ESP32-S3)"]
        ESP["Node-1 (sonometri-esp32s3-01) | Node-2 (sonometri-esp32s3-02) | Node-3 (sonometri-esp32s3-03)"]
    end

    subgraph L2["2. INGEST & DECISION LAYER"]
        direction LR
        ING["INGEST & GEOFENCE\nPOST /api/ingest\nGET & POST /api/location"]
        ENG["MESIN ALERT TERPADU\nlib/alerts.js + /api/alerts\n(Bearer SONOMETRI_ALERT_KEY)"]
        ING -->|"Trigger"| ENG
    end

    subgraph L3["3. NEON POSTGRESQL 16 (5 Tabel Permanen)"]
        direction LR
        DB_D[("DATA & GEO\nsuara_readings\nsuara_live_spectrum\nsuara_wifi_anchors")]
        DB_Q[("ALERT QUEUE\nsuara_alert_cursor\nsuara_alert_queue")]
    end

    subgraph L4["4. OUTPUT - Web Dashboard & Notifikasi Rp 0 Selamanya"]
        direction LR
        WEB["READ API -> WEB UI\n/api/history, /api/export.csv, /api/metrics\nTab SLM + DATA Zero-Scroll + Peta"]
        NTFY["UTAMA AKTIF: ntfy.sh Push\nRp 0 Selamanya - Multi-HP\nTap -> Buka Dashboard"]
        OPT["OPSIONAL / BACKUP\nTelegram Bot (Rp 0)\nOpenWA PR #3 (Grup WA)\nCallMeBot WA"]
    end

    ESP -->|"HTTPS JSON + Wi-Fi BSSID"| ING
    ING --> DB_D
    ENG --> DB_Q
    DB_D -->|"L1/L2 Cache Shield"| WEB
    DB_Q -->|"Push Real-Time"| NTFY
    DB_Q -.->|"Fan-Out / Cloud Pull"| OPT

    classDef edge fill:#e8f1fb,stroke:#0054a6,stroke-width:2px,color:#0f172a
    classDef api fill:#eef2ff,stroke:#1b2a6b,stroke-width:2px,color:#0f172a
    classDef db fill:#ecfeff,stroke:#0891b2,stroke-width:2px,color:#0f172a
    classDef active fill:#ecfdf5,stroke:#059669,stroke-width:2.5px,color:#064e3b
    classDef opt fill:#fffbeb,stroke:#d97706,stroke-width:1.5px,stroke-dasharray: 4 3,color:#78350f

    class ESP edge
    class ING,ENG api
    class DB_D,DB_Q db
    class WEB,NTFY active
    class OPT opt
```

### Tabel Database Neon PostgreSQL 16 (5 Tabel Permanen)
1. `suara_readings` - Rekap 60 detik (`LAeq`, `LZeq`, `LCeq`, `LAFmax`, `L10`, `L90`, 31 pita `oct31` 20 Hz - 20 kHz, profil Konsep C, koordinat live, kesehatan memori).
2. `suara_live_spectrum` - Cache spektrum live 10 detik untuk respons instan tab SLM.
3. `suara_wifi_anchors` - Titik jangkar (*anchor*) terpasang (`DEVICE:<device_id>`) dan fingerprint BSSID Wi-Fi untuk deteksi pencurian (*Anti-Theft Geofence*).
4. `suara_alert_cursor` - Status state-machine hysteresis per node (`above_noise`, `last_ts_ms`, `last_security_status`, `last_theft_alert_ms`).
5. `suara_alert_queue` - Antrean persisten seluruh event alert (`pending`, `sending`, `accepted`, `failed`, `expired`, `unknown`) agar tidak ada peringatan yang hilang.

---

## Menjalankan Preview Lokal
Memerlukan Node.js v22 ke atas (memakai `node:sqlite` bawaan):

```powershell
cd d:\NoiseMonitoring\NoiseMonitoring\ESP32\web
node local-server.mjs
```

Buka `http://localhost:3000/` di browser. Server lokal otomatis:
1. Menyimpan data permanen ke `suara_7d.sqlite`.
2. Mengambil telemetri live (termasuk 31-band 1/3-octave dan 96-bin FFT) dari ESP32 di jaringan lokal bila tersambung.
3. Meneruskan rekaman ke `https://sonometri.vercel.app/api/ingest` setiap 15 detik.
4. Menyediakan unduhan CSV permanen (`/api/export.csv?range=all`), 31 hari (`/api/export.csv?range=31d`), dan metrik Grafana (`/api/metrics`).

---

## Sistem Alert Terpadu Rp 0 Selamanya (`lib/alerts.js` + `api/alerts.js`)

Backend `/api/ingest` otomatis mengevaluasi **2 pemicu alert** per node (`SONOMETRI Node-1`, `Node-2`, `Node-3`):
1. **Kebisingan (`NOISE_HIGH`)**: aktif saat `LAeq >= ALERT_NOISE_THRESHOLD_DBA` (default `75 dBA`), dan baru siap memicu ulang setelah turun ke `<= threshold - ALERT_NOISE_HYSTERESIS_DBA` (`72 dBA`).
2. **Anti-Theft (`THEFT_MOVED` / `THEFT_TAMPER`)**: aktif saat node berpindah keluar radius geofence terverifikasi (dilengkapi filter anti-false-alarm untuk IP kasar `> 1 km`) atau terdeteksi guncangan `>= 105 dB` lalu offline.

### Opsi A - Serverless 24/7 Rp 0 di Vercel (Tanpa PC Menyala)
Atur Environment Variables berikut di **Vercel Project Settings** sebagai **Secret** (JANGAN pernah di-hardcode di Git):

1. **Kanal Utama Aktif: `ntfy.sh` Push Notification (Rp 0 Selamanya, Multi-HP Otomatis, Open-Source)**
   - Set Vercel Secret: `NTFY_TOPIC=sonometri-ta22-<kode_rahasia_acak>` (alias `SONOMETRI_NTFY_TOPIC`).
   - Opsional ganti server ke self-host kapan saja: `NTFY_URL=https://ntfy.domainkamu.com`.
   - Cara pakai di HP (15 detik): instal aplikasi **ntfy** (Android/iOS), klik `+`, masukkan nama topik rahasia tersebut. Semua HP yang subscribe langsung menerima notifikasi serentak dalam `< 1 detik`, dan mengetuk notifikasi langsung membuka `https://sonometri.vercel.app/`.
2. **Proteksi Endpoint Admin Alert (`SONOMETRI_ALERT_KEY`)**
   - Set Vercel Secret: `SONOMETRI_ALERT_KEY=<token_rahasia_panjang>`.
   - Mengunci `POST /api/alerts` (`action: "test"` / `"finish"`) dan `GET /api/alerts?action=claim` dengan `timingSafeEqual(sha256)`, tanpa memutus akses push `POST /api/ingest` dari 3 node ESP32-S3.
3. **Backup Multi-Penerima / Grup Rp 0 Selamanya: Telegram Bot API**
   - `TELEGRAM_BOT_TOKEN=<token_dari_BotFather>`
   - `TELEGRAM_CHAT_ID=<id1>,<id2>` (atau 1 ID Grup `-100...`).
4. **Opsional WhatsApp Direct: CallMeBot (Catatan Status Slot)**
   - Per 2 Januari 2027, slot bot gratis publik CallMeBot sedang penuh (*"The bot is currently full"*). Kode adapter tetap siap pakai otomatis jika slot kembali terbuka:
   - 1 penerima: `CALLMEBOT_PHONE=628xxxxxxxxxx` + `CALLMEBOT_APIKEY=<apikey>`
   - Banyak penerima: `CALLMEBOT_RECIPIENTS=62822xxxx:apikey1,62812xxxx:apikey2`

### Uji Koneksi Alert Live (Dilindungi Bearer Token)
```powershell
curl -X POST https://sonometri.vercel.app/api/alerts `
  -H "Authorization: Bearer <SONOMETRI_ALERT_KEY>" `
  -H "Content-Type: application/json" `
  -d '{"action":"test","device_id":"sonometri-esp32s3-01"}'
```

### Opsi B - OpenWA Worker Lokal / Grup WhatsApp Tim (Integrasi PR #3)
Jika ingin mengirim alert ke **Grup WhatsApp** memakai [open-wa Easy API (`@open-wa/wa-automate`)](https://openwa.dev/docs/getting-started/easy-api):
- **Mode Cloud Pull (menarik antrean semua 3 Node dari Neon/Vercel)**:
  ```dotenv
  CLOUD_ALERTS_URL=https://sonometri.vercel.app/api/alerts
  SONOMETRI_ALERT_KEY=<token_admin_alert>
  OPENWA_URL=http://127.0.0.1:8080
  OPENWA_API_KEY=<WA_API_KEY>
  OPENWA_CHAT_ID=628xxxxxxxxxx@c.us
  OPENWA_DEVICE_ID=all
  ```
  Jalankan: `node --env-file=.env.local openwa-alerts.mjs`
- **Mode SQLite Lokal (PR #3 asli)**: biarkan `CLOUD_ALERTS_URL=` kosong dan jalankan `local-server.mjs` + `openwa-alerts.mjs`.

---

## Pengujian Otomatis & Deploy
```powershell
# Jalankan unit test cloud + OpenWA PR #3 (3/3 PASS)
node --test ESP32/tests/web/test_cloud_alerts.mjs ESP32/tests/web/test_openwa_alerts.mjs

# Deploy produksi otomatis saat git push origin main, atau manual via CLI:
cd d:\NoiseMonitoring\NoiseMonitoring\ESP32\web
vercel --prod
```
Pastikan `DATABASE_URL` (Neon PostgreSQL), `NTFY_TOPIC`, dan `SONOMETRI_ALERT_KEY` terpasang sebagai **Secret** di Vercel Project Settings.
