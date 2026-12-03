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

## Deploy ke Vercel
```powershell
cd d:\NoiseMonitoring\NoiseMonitoring\ESP32\web
vercel --prod
```
Pastikan Environment Variable `DATABASE_URL` (Neon PostgreSQL) terpasang di Vercel Project Settings untuk retensi permanen.
