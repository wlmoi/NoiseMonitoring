# SUARA Remote Monitor

Dashboard pembacaan jarak jauh untuk satu ESP32. Jalurnya ESP32 melalui Wi-Fi lokal ke broker MQTTS, lalu backend menyimpan data di SQLite dan melayani frontend melalui HTTPS. Dashboard lokal ESP32 dan Arduino Serial Monitor tetap bisa dipakai saat perangkat terhubung.

## Mulai cepat dari Wi-Fi lokal (tanpa broker)

1. Sambungkan ESP32 dan komputer yang menjalankan backend ke jaringan yang sama. Jika IP ESP32 berubah, ambil alamat STA dari `wifi status` di Arduino Serial Monitor.
2. Dari folder `suara-remote`, jalankan PowerShell berikut. Ganti kedua IP jika jaringan berbeda. IP untuk `-BindAddress` adalah IP komputer, bukan IP ESP32.

```powershell
.\start-lan.ps1 -Esp32Url 'http://192.168.137.97' -BindAddress '192.168.137.1'
```

3. Masukkan password dashboard yang kamu pilih. Selama terminal menjalankan backend, buka `http://192.168.137.1:8080/` dari perangkat di jaringan yang sama. Masuk dengan username `viewer`. Jika ingin membatasi tampilan ke komputer backend saja, hapus `-BindAddress` dan buka `http://127.0.0.1:8080/`.
4. Backend mengambil metrik dari ESP32 setiap beberapa detik dan menyimpan histori di `suara.sqlite`. Jika perangkat lain gagal membuka dashboard, cek apakah jaringan mengizinkan koneksi antarperangkat dan apakah firewall host mengizinkan port TCP 8080 pada profil Private. Akses HTTP LAN memakai password tanpa enkripsi, jadi gunakan di jaringan tepercaya. Untuk jaringan bersama, gunakan reverse proxy HTTPS dan biarkan backend terikat ke loopback.

Dashboard lengkap firmware, termasuk waveform 10 detik, rekaman, terminal, dan kalibrasi, tetap dibuka langsung lewat alamat ESP32. Dashboard backend di port 8080 menampilkan histori level dan ekspor CSV.

## Yang tampil di internet

LAeq, LZeq, LCeq, status penerimaan, penanda kualitas, grafik tren LAeq, dan CSV. Backend hanya menyimpan bidang akustik yang ditampilkan dan menyimpan data hingga tujuh hari. Grafik membiarkan jeda ketika kualitas sampel gagal. CSV dan status kualitas tetap memperlihatkan data yang diterima. Waveform, terminal, dan pengaturan kalibrasi tersedia di dashboard lokal perangkat.

## 1. Siapkan broker

Gunakan broker MQTT yang dapat dijangkau ESP32 melalui internet, dengan MQTTS dan sertifikat dari CA publik. Buat dua kredensial terpisah:

- Akun ESP32 hanya boleh menerbitkan `suara/dev_001/measurement`, `suara/dev_001/octave`, dan `suara/dev_001/status`.
- Akun backend hanya perlu berlangganan `suara/dev_001/measurement` dan `suara/dev_001/status`.

Gunakan hostname yang cocok dengan sertifikat broker. Perangkat perlu dapat menjangkau DNS, layanan waktu SNTP, dan port MQTTS (biasanya 8883). Broker perlu dapat menerima pesan status retained dan Last Will.

## 2. Hubungkan firmware

1. Sambungkan SUARA ke Wi-Fi seperti pada [panduan ESP32](../esp32.md). Biarkan Serial Monitor tertutup saat melakukan flash.
2. Dari terminal ESP-IDF v5.3.2, masuk ke folder `ESP32`. Jalankan `idf.py menuconfig`, lalu buka **SUARA Wi-Fi & Network Configuration**.
3. Isi **Remote MQTT broker URI** dengan `mqtts://nama-broker:8883` dan isi akun publisher. Simpan ke `sdkconfig` lokal yang diabaikan Git. Hindari menambahkan kredensial ke URI atau mendistribusikan binary yang memuat kredensial.
4. Jalankan `python web/pack_assets.py` bila aset dashboard lokal diperbarui, dilanjutkan `idf.py build`. Untuk perangkat dengan tabel partisi SUARA yang sudah terpasang, jalankan `idf.py -p COM10 app-flash` dengan port yang sesuai.
5. Biarkan ESP32 terhubung ke Wi-Fi. Firmware menunggu waktu sistem tersinkron sebelum memulai MQTTS. Jalankan `mqtt status` untuk mengecek koneksi dan penghitung pengiriman.

Membiarkan URI kosong menjaga mode lokal. Koneksi internet langsung tidak membutuhkan port forwarding ke ESP32.

## 3. Jalankan backend dan frontend pada VPS

Server ini membutuhkan proses Node.js yang berjalan terus, ruang penyimpanan persisten, DNS bila memakai nama domain, serta reverse proxy HTTPS. Jalankan di folder ini dengan Node.js 22.13 atau lebih baru:

```sh
npm ci --omit=dev
node --env-file=.env server.mjs
```

Buat `.env` di host, di luar Git. Batasi akses file ini ke akun yang menjalankan layanan. Gunakan akun pembaca broker pada contoh berikut:

```dotenv
MQTT_URL=mqtts://nama-broker:8883
MQTT_USERNAME=nama-akun-pembaca
MQTT_PASSWORD=isi-rahasia-akun-pembaca
DASHBOARD_PASSWORD=isi-password-acak-minimal-16-karakter
SUARA_DEVICE=dev_001
SUARA_DB=./suara.sqlite
PORT=8080
```

Jalankan dengan pengelola proses host agar layanan mulai kembali setelah restart. Atur reverse proxy HTTPS pada domain dashboard menuju `127.0.0.1:8080`. Contoh konfigurasi Caddy:

```caddyfile
monitor.example.org {
    reverse_proxy 127.0.0.1:8080
}
```

Buka domain HTTPS dan masuk dengan username `viewer` dan password dashboard. Pengguna bisa menonton dari jaringan mana pun yang dapat menjangkau domain itu. Port backend tetap terikat ke loopback.

## 4. Verifikasi dari jaringan lain

- Di Serial Monitor, `mqtt status` menunjukkan koneksi aktif dan penghitung TX naik.
- Dari ponsel dengan Wi-Fi dimatikan, buka dashboard HTTPS. Waktu penerimaan harus bergerak maju.
- Putuskan Wi-Fi ESP32 sebentar. Dashboard harus menandai data terakhir setelah kiriman berhenti, lalu kembali menerima data setelah koneksi pulih.
- Jika pengukuran tidak valid, periksa penanda kualitas dan CSV. Uji transport MQTT terpisah dari uji akurasi SPL.
