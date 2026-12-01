# Kamera otomatis Raspberry Pi 3 B

Gunakan Raspberry Pi OS Lite **Bookworm 64-bit** dengan Python 3.11, koneksi internet saat instalasi,
dan kamera USB UVC atau kamera CSI yang dikenali Picamera2. Pasang kabel CSI ketika daya Pi dimatikan.
Salin folder `B200/Traffic-CV` dari cabang `streamlit-b200` ke Pi. Untuk memasang layanan dari terminal Pi:

```bash
cd B200/Traffic-CV
bash pi/install.sh
```

Installer memasang dependensi dan menguji model sebelum mengaktifkan layanan saat boot. Program mencari
kamera USB yang menghasilkan gambar, lalu mencoba CSI. Jika kamera terlepas, program mencari kembali
setiap tiga detik. YOLO11n berjalan pada CPU Pi dan mengirim gambar JPEG beranotasi beserta hasil deteksi.
Kecepatan pemrosesan dapat dibaca melalui `/status` setelah kamera terhubung. Layanan ini menangani gambar.
Analisis suara pada situs menggunakan berkas rekaman.

Untuk membuka tampilan dari laptop, gunakan akun dan alamat Pi yang sebenarnya:

```bash
ssh -L 8766:127.0.0.1:8766 akun@raspberrypi.local
```

Buka [kamera](http://127.0.0.1:8766/stream) dan [status](http://127.0.0.1:8766/status) pada laptop.
Kamera hanya mendengarkan koneksi loopback pada Pi. Status `running` menyertakan nama kamera, waktu proses
dan daftar kendaraan dengan kelas, skor, dan batas kotak dalam piksel. Status `waiting` menyertakan
penyebabnya. Jika kamera belum muncul, periksa kabel dan jalankan `journalctl -u b200-vision -f` pada Pi.
Untuk menghentikan layanan dan menonaktifkannya saat boot, jalankan `sudo systemctl disable --now b200-vision`.

Uji penerimaan pada perangkat: periksa status sesudah boot dengan kamera terpasang, buka gambar,
lepas dan pasang kembali kamera USB, kemudian pastikan status kembali ke `running` dan gambarnya diperbarui.
Uji lokal memakai sumber gambar pengganti. Waktu proses aktual dan sambungan kamera fisik memerlukan Pi.
