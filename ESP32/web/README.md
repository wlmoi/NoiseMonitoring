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

## Peringatan WhatsApp lokal dengan OpenWA

ESP32-S3 → dashboard lokal melalui Wi-Fi LAN → SQLite → `openwa-alerts.mjs` → OpenWA Easy API → WhatsApp.

1. Sambungkan ESP32-S3 dan komputer ke jaringan yang sama. Untuk Arduino SUARA V7, gunakan `ESP32_LAN_API=live` dan cek `http://IP_ESP32/api/live`. Untuk firmware ESP-IDF di `ESP32/main/`, gunakan `ESP32_LAN_API=metrics` dan cek `http://IP_ESP32/api/metrics`. Dashboard memakai `laeq` dari endpoint tersebut. Untuk ESP-IDF, dashboard juga mensyaratkan `measurement_valid: true` serta `partial: false`.
2. Jalankan [open-wa Easy API (`@open-wa/wa-automate`)](https://openwa.dev/docs/getting-started/easy-api), siapkan `WA_API_KEY`, dan tautkan akun WhatsApp. Gunakan chat yang sudah ada. `/health` akan menampilkan `connected: true` dan `session.ready: true` setelah sesi siap.
3. Buat `.env.local` di folder `ESP32/web`. Isi alamat perangkat, kunci OpenWA, chat tujuan, dan ambang uji. Gunakan SQLite lokal dengan membiarkan `TIMESCALE_URL`, `DATABASE_URL`, `POSTGRES_URL` dan `POSTGRES_PRISMA_URL` kosong untuk dashboard ini.

   ```dotenv
   ESP32_URL=http://192.168.137.17
   ESP32_LAN_API=live
   VERCEL_PUSH_URL=
   OPENWA_URL=http://127.0.0.1:8080
   OPENWA_API_KEY=ganti-dengan-WA_API_KEY
   OPENWA_CHAT_ID=6281234567890@c.us
   OPENWA_ALERT_THRESHOLD_DBA=75
   OPENWA_ALERT_HYSTERESIS_DBA=3
   ```

4. Dari folder `ESP32/web`, jalankan dashboard dan worker di terminal berbeda. Buka dashboard di `http://localhost:3000/`.

   ```powershell
   node --env-file=.env.local local-server.mjs
   ```

   ```powershell
   node --env-file=.env.local openwa-alerts.mjs
   ```

`VERCEL_PUSH_URL=` mematikan penerusan cloud dari dashboard lokal. Jika memakai `POST /api/ingest` sebagai sumber, set `ESP32_URL=` untuk mematikan polling, set `INGEST_API_KEY` dan gunakan Bearer token tersebut saat ingest. Worker memantau `sonometri-esp32s3-01` secara default. Ubah `OPENWA_DEVICE_ID` jika ID yang tersimpan berbeda. Kedua proses memakai `suara_7d.sqlite` atau path yang sama pada `SUARA_DB`.

Dengan contoh 75 dBA, worker membuat satu peringatan saat pembacaan baru mencapai ambang. Pembacaan harus turun ke 72 dBA atau lebih rendah sebelum peringatan berikutnya dapat dibuat. Pilih ambang sesuai kebutuhan pemantauan. Worker melewati data yang sudah ada saat pertama dinyalakan dan mengabaikan pengukuran berumur lebih dari dua menit. SQLite menyimpan posisi baca dan antrean agar keduanya bertahan saat proses restart. Antrean menunggu sesi OpenWA siap dan kedaluwarsa lima menit sejak pengukuran. Status `accepted` berarti OpenWA memberi ID pesan. Untuk `unknown`, periksa chat sebelum mengirim ulang.

Riwayat dapat diperiksa pada tabel SQLite `suara_openwa_alerts`.

```sql
SELECT reading_id, device_id, laeq_db, status, message_id
FROM suara_openwa_alerts ORDER BY reading_id DESC LIMIT 10;
```

## Deploy ke Vercel
```powershell
cd d:\NoiseMonitoring\NoiseMonitoring\ESP32\web
vercel --prod
```
Pastikan Environment Variable `DATABASE_URL` (Neon PostgreSQL) terpasang di Vercel Project Settings untuk retensi permanen.
