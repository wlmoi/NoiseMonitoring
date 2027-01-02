# SONOMETRI Web Dashboard (ESP32/web)

Web dashboard publik berbasis **Vercel Serverless, Neon PostgreSQL Permanen, SQLite Lokal, dan Grafana Prometheus Metrics** untuk instrumen pemantau kebisingan **SONOMETRI SUARA V7 ESP32-S3**.

## Lokasi Murni
Seluruh file web, API serverless Vercel, dan server jembatan lokal berada murni di folder `ESP32/web/`.

## Menjalankan Preview Lokal
Memerlukan Node.js v22 ke atas (memakai `node:sqlite` bawaan):

```powershell
cd d:\NoiseMonitoring\NoiseMonitoring\ESP32\web
node local-server.mjs
```

Buka `http://localhost:3000/` di browser. Server lokal otomatis:
1. Menyimpan data permanen ke `suara_7d.sqlite`.
2. Mengambil telemetri live (termasuk 31-band 1/3-octave dan 96-bin FFT) dari ESP32 (`http://192.168.137.17`) bila tersambung di jaringan lokal.
3. Meneruskan rekaman ke `https://sonometri.vercel.app/api/ingest` setiap 15 detik.
4. Menyediakan unduhan CSV permanen (`/api/export.csv?range=all`), 31 hari (`/api/export.csv?range=31d`), dan metrik Grafana (`/api/metrics`).

## Sistem Alert Terpadu Rp 0 (Noise + Anti-Theft: CallMeBot WA, Telegram, ntfy, & OpenWA PR #3)

Backend `/api/ingest` + `lib/alerts.js` + `/api/alerts` otomatis mengevaluasi **2 pemicu alert** per node (`Node-1`, `Node-2`, `Node-3`) menggunakan antrean persisten (`suara_alert_queue`) dan hysteresis anti-spam (dari PR #3):
1. **Kebisingan (`NOISE_HIGH`)**: aktif saat `LAeq >= ALERT_NOISE_THRESHOLD_DBA` (default `75 dBA`), baru aktif ulang setelah turun ke `<= threshold - ALERT_NOISE_HYSTERESIS_DBA` (`72 dBA`).
2. **Anti-Theft (`THEFT_MOVED` / `THEFT_TAMPER`)**: aktif saat node berpindah keluar radius geofence atau terdeteksi guncangan `>= 105 dB` lalu offline.

### Opsi A - Serverless 24/7 Rp 0 di Vercel (Tanpa PC Menyala)
Atur salah satu atau kombinasi Environment Variables berikut di **Vercel Project Settings** (JANGAN hardcode di Git):
- **WhatsApp Multi-Penerima via CallMeBot (Rp 0, 0 risiko ban nomor pribadi)**:
  1. Setiap penerima menyimpan nomor CallMeBot (`+34 644 71 98 38`) dan mengirim pesan WA: `I allow callmebot to send me messages` untuk memperoleh `apikey` masing-masing.
  2. Isi di Vercel Env:
     - 1 orang: `CALLMEBOT_PHONE=628xxxxxxxxxx` + `CALLMEBOT_APIKEY=<apikey>`
     - Banyak orang sekaligus: `CALLMEBOT_RECIPIENTS=62822xxxx:apikey1,62812xxxx:apikey2,62813xxxx:apikey3`
- **Backup Multi-Penerima / Grup 99.99% Uptime Rp 0 (Telegram Bot / ntfy.sh)**:
  - Telegram: `TELEGRAM_BOT_TOKEN=<token>`, `TELEGRAM_CHAT_ID=<id1>,<id2>` (atau 1 ID Grup `-100...`)
  - ntfy Push (Android/iOS): `NTFY_TOPIC=<topik_rahasia>` (semua orang yang subscribe topik tersebut langsung menerima notifikasi serentak)
- **Uji Koneksi Live**:
  ```powershell
  curl -X POST https://sonometri.vercel.app/api/alerts -H "Authorization: Bearer <INGEST_API_KEY>" -H "Content-Type: application/json" -d '{"action":"test"}'
  ```

### Opsi B - OpenWA Worker Lokal / Grup WA Tim (PR #3)
Jika ingin mengirim ke **Grup WA** via [open-wa Easy API (`@open-wa/wa-automate`)](https://openwa.dev/docs/getting-started/easy-api):
- **Mode Cloud Pull (menarik antrean 3 Node dari Neon/Vercel)**:
  ```dotenv
  CLOUD_ALERTS_URL=https://sonometri.vercel.app/api/alerts
  INGEST_API_KEY=<token_ingest>
  OPENWA_URL=http://127.0.0.1:8080
  OPENWA_API_KEY=<WA_API_KEY>
  OPENWA_CHAT_ID=628xxxxxxxxxx@c.us
  OPENWA_DEVICE_ID=all
  ```
  Jalankan: `node --env-file=.env.local openwa-alerts.mjs`
- **Mode SQLite Lokal (PR #3 asli)**: biarkan `CLOUD_ALERTS_URL=` kosong dan jalankan `local-server.mjs` + `openwa-alerts.mjs`.

## Deploy ke Vercel
```powershell
cd d:\NoiseMonitoring\NoiseMonitoring\ESP32\web
vercel --prod
```
Pastikan Environment Variable `DATABASE_URL` (Neon PostgreSQL) terpasang di Vercel Project Settings untuk retensi permanen.
