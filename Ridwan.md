# Penugasan Bang Ridwan – Desain dashboard SUARA

**Penanggung jawab** Bang Ridwan

**Prioritas** Live Analyzer, dilanjutkan dashboard monitoring jarak jauh

Bang Ridwan, tolong rapikan tampilan dashboard SUARA supaya nyaman dipakai saat pengujian di lab dan mudah dibaca dari laptop maupun ponsel. Jadikan [Live Analyzer di ESP32](http://192.168.137.97/?view=clean) sebagai acuan saat berada di jaringan perangkat. Pertahankan logo SUARA dan struktur navigasi yang sudah dikenal tim.

## Yang perlu dikerjakan

- **Live Analyzer.** Jadikan LAeq dan waveform sebagai fokus utama. Buat interval dan satuan pengukuran mudah ditemukan. Tempatkan status mikrofon, koneksi, kalibrasi, dan kualitas data dekat dengan angka yang dipengaruhinya.
- **Waveform dan kontrol.** Tampilkan waveform otomatis sebagai jendela 10 detik. Pertahankan FFT, 1/3 oktaf, pencatatan 1 detik, review snapshot, ekspor CSV, dan akses Terminal. Saat sampel hilang atau alat putus, tampilkan jeda dan waktu pembaruan terakhir. Untuk sesi dengan gain estimasi pabrik, tampilkan status kalibrasi di dekat pembacaan dBA.
- **Dashboard jarak jauh.** Pakai gaya visual yang sama untuk ringkasan LAeq, LZeq, LCeq, tren terhadap waktu, status perangkat, histori dan CSV. Siapkan tampilan saat data baru, data lama, koneksi putus, dan histori kosong. Gunakan unit dan zona waktu yang terbaca.
- **Serah terima.** Perlihatkan screenshot Live Analyzer dan dashboard jarak jauh pada desktop dan ponsel. Sertakan satu contoh saat data masuk dan satu contoh saat data terputus. Uji kembali navigasi, grafik otomatis, histori, dan ekspor CSV dengan perangkat atau data uji yang diberi label.

## Arsitektur web

| Jalur | Alur data | Fungsi dan lokasi kode |
| --- | --- | --- |
| Dashboard lokal di ESP32 | INMP441 → ESP32-S3 → HTTP/WebSocket → browser satu jaringan | Firmware menghitung level, FFT, dan waveform. Halaman di `ESP32/web/` disajikan oleh `ESP32/components/web_server/`. Browser memakai `GET /api/metrics` dan `/ws/telemetry`. Waveform 10 detik, kalibrasi, rekaman, dan Terminal dilayani langsung oleh perangkat. |
| Dashboard histori di LAN | ESP32 `/api/metrics` → backend Node.js di laptop → SQLite → `/api/measurements` → browser | Backend di `suara-remote/server.mjs`, frontend di `suara-remote/public/`. ESP32 dan laptop backend harus satu jaringan. Akses browser melalui IP laptop pada port `8080`. Cara menjalankan ada di `suara-remote/README.md`. |
| Dashboard monitoring internet | ESP32 → Wi-Fi lokal → broker MQTTS → backend Node.js dengan SQLite persisten → HTTPS → browser | ESP32 mengirim metrik dari jaringan tempat alat dipasang. Backend berjalan terus di server dan melayani frontend lewat HTTPS. Jika frontend ditempatkan di Vercel, browser tetap mengambil data dari API HTTPS backend. Broker dan backend produksi masih perlu dipasang dan diuji dari jaringan lain. |

### Batas pengembangan UI

- Lokasi perubahan utama untuk dashboard perangkat adalah `ESP32/web/index.html`, `styles.css`, `analyzer.js`, dan `waveform.js`. Firmware menyematkan aset web, jadi setelah aset berubah jalankan `python web/pack_assets.py` dari `ESP32` sebelum build firmware.
- Untuk dashboard jarak jauh, mulai dari `suara-remote/public/index.html`, `styles.css`, dan `app.js`. API histori menyediakan metrik dan penanda kualitas. Waveform audio mentah, Terminal, dan kontrol kalibrasi berada di dashboard lokal. Kata sandi dan token perangkat dikelola di sisi perangkat atau server.
- Verifikasi Live Analyzer di jaringan yang sama dengan ESP32. Untuk uji internet, buka frontend dari jaringan lain dan cocokkan waktu data yang tampil dengan waktu data diterima backend.

## Titik awal

Gunakan `william.md` untuk membaca hasil uji perangkat dan status deployment. Per 30 November 2026, pembaruan Live Analyzer dan folder `suara-remote/` tersedia pada salinan kerja pengembangan. Minta versi kode tersebut dari William jika belum muncul pada branch yang dipakai untuk desain.
