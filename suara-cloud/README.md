# SUARA Cloud — 7-Day Noise Monitoring Web & Grafana Architecture

Web dashboard publik berbasis **Vercel Serverless + PostgreSQL (Supabase/Neon) / SQLite Lokal + Grafana Prometheus Metrics** untuk **SUARA V7 ESP32-S3**.

## Kenapa Arsitektur Ini Dibuat
- Wi-Fi kampus **Eduroam (ITB)** biasanya mengaktifkan *AP Client Isolation*, sehingga laptop di jaringan yang sama tidak bisa membuka IP lokal ESP32 secara langsung.
- Dengan skema **ESP32-S3 → HTTPS POST (`POST /api/ingest`) → Vercel + Postgres (7 Hari)**, data masuk otomatis setiap menit dan dapat diakses publik melalui HP, laptop, maupun **Grafana Cloud**.

## Menjalankan Preview Lokal (Langsung di Browser)
Memerlukan Node.js v22+ (tanpa `npm install`, memakai `node:sqlite` bawaan):

```powershell
cd d:\NoiseMonitoring\NoiseMonitoring\suara-cloud
node local-server.mjs
```

Buka **`http://localhost:3000/`** di browser. Server lokal otomatis:
1. Menyimpan data 7 hari penuh ke `suara_7d.sqlite`.
2. Mengambil data live dari ESP32 (`http://192.168.137.17`) secara otomatis bila tersambung di hotspot.
3. Menerima push `POST /api/ingest` dari ESP32 (termasuk saat tersambung ke Eduroam).
4. Menyediakan ekspor CSV 7 hari (`/api/export.csv?range=7d`) dan metrik Grafana (`/api/metrics`).

## Deploy ke Vercel (Gratis, 100% Free Tier)
1. Siapkan database PostgreSQL gratis di **Supabase** atau **Neon** dan jalankan [schema.sql](schema.sql).
2. Deploy folder `suara-cloud`:
   ```powershell
   cd d:\NoiseMonitoring\NoiseMonitoring\suara-cloud
   npx vercel --prod
   ```
3. Tambahkan Environment Variables di Vercel Project Settings:
   - `DATABASE_URL` = connection string PostgreSQL dari Supabase/Neon.
   - `INGEST_API_KEY` = token rahasia untuk autentikasi `POST /api/ingest`.
4. Di Serial Monitor ESP32-S3 (`COM10`, `115200 baud`), aktifkan cloud push:
   ```text
   cloud https://nama-proyek.vercel.app/api/ingest|<INGEST_API_KEY>
   ```
