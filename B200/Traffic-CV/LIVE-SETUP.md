# B200 Traffic Live — Windows dan Raspberry Pi 3 Model B

Dashboard menerima kamera fisik. Gunakan webcam laptop untuk uji awal, atau pasang kamera USB UVC ke Raspberry Pi. Raspberry Pi menangkap gambar dan laptop menjalankan YOLO11n serta pelacakan. Dashboard berjalan di `127.0.0.1:8765`.

## Uji kamera laptop

Tutup aplikasi lain yang sedang memakai webcam. Di PowerShell:

```powershell
Set-Location 'D:\NoiseMonitoring\NoiseMonitoring\B200\Traffic-CV'
powershell -NoProfile -ExecutionPolicy Bypass -File .\Start-Live.ps1 -Setup
```

`-Setup` hanya dibutuhkan untuk menyiapkan lingkungan Python 3.11 di `.venv-live`. Untuk menjalankan lagi tanpa instalasi, hilangkan `-Setup`. Kalau dependensi sudah ada di Python yang aktif, gunakan `-UseSystemPython`. Untuk webcam kedua, tambahkan `-Camera 1`.

Jika status **Gambar gelap**, periksa penutup fisik webcam dan buka aplikasi **Kamera** Windows. Tutup aplikasi Kamera sebelum menjalankan dashboard kembali. Dashboard memakai format yang dipilih driver Windows. Jika aplikasi Kamera Windows menampilkan video normal tetapi dashboard tetap gelap, coba `-Backend msmf`. Untuk perangkat yang mendukung format YUY2, coba `-Backend dshow -PixelFormat yuy2`.

## Jalankan kamera Raspberry Pi 3 B

1. Jika Pi belum memiliki OS, siapkan **Raspberry Pi OS Lite 64-bit** di microSD lewat Raspberry Pi Imager. Di pengaturan Imager, buat akun, aktifkan SSH, dan atur nama host serta Wi-Fi. Untuk Pi yang sudah punya OS dan SSH, pakai akun serta alamat IP yang ada.
2. Beri daya melalui adaptor micro-USB 5 V/2,5 A. Hubungkan Pi dan laptop ke jaringan yang sama lewat Ethernet atau Wi-Fi, lalu colok kamera USB UVC ke port USB Pi. Port micro-USB Pi 3 B hanya untuk daya dan model ini tidak mendukung USB gadget/OTG ke laptop. Jika ingin koneksi berkabel dari USB laptop, gunakan adaptor USB-ke-Ethernet di laptop dan hubungkan ke jaringan yang sama dengan Pi. [Dokumentasi OTG Raspberry Pi](https://pip-assets.raspberrypi.com/categories/685-app-notes-guides-whitepapers/documents/RP-009276-WP-1-Using%20OTG%20mode%20on%20Raspberry%20Pi%20SBCs)
3. Login ke Pi dan pasang runtime kamera sekali. Ganti `akun@raspberrypi.local` dengan akun dan alamat Pi yang sebenarnya.

   ```powershell
   ssh akun@raspberrypi.local
   ```

   ```bash
   sudo apt-get update
   sudo apt-get install -y python3-opencv v4l-utils
   v4l2-ctl --list-devices
   exit
   ```

4. Di terminal PowerShell pertama, salin program kamera dan buka terowongan SSH. Gunakan `-Camera 1` jika perangkat capture yang benar adalah `/dev/video1`.

   ```powershell
   Set-Location 'D:\NoiseMonitoring\NoiseMonitoring\B200\Traffic-CV'
   powershell -NoProfile -ExecutionPolicy Bypass -File .\Connect-Pi3B.ps1 -Target akun@raspberrypi.local
   ```

5. Biarkan terminal pertama tetap terbuka. Dari terminal kedua, mulai dashboard laptop:

   ```powershell
   Set-Location 'D:\NoiseMonitoring\NoiseMonitoring\B200\Traffic-CV'
   powershell -NoProfile -ExecutionPolicy Bypass -File .\Start-Live.ps1 -PiPort 8766
   ```

Jika dashboard menampilkan koneksi terputus, lihat pesan di terminal Pi. `http://127.0.0.1:8766/status` juga menampilkan status agen lewat terowongan SSH. Tekan Ctrl+C di kedua terminal untuk menghentikan sesi. Kamera CSI/libcamera memerlukan jalur capture terpisah; langkah ini menggunakan perangkat V4L2 USB UVC.

## Membaca FPS dan hasil deteksi

- **FPS diterima laptop** dihitung dari frame kamera yang berhasil dibaca laptop. **FPS deteksi** dihitung dari frame yang sudah selesai diproses. Keduanya memakai jendela waktu tiga detik. Kotak kendaraan hanya tampil bersama frame yang dianalisis.
- Profil awal memakai YOLO11n lokal, resolusi inferensi 320, dan satu slot frame terbaru. Ketika kamera lebih cepat dari model, frame lama dilewatkan dan penghitungnya ditampilkan. Kamera Pi diminta memakai 640×480 pada 30 FPS; kamera harus mendukung mode tersebut. Gunakan `-ImageSize 416` untuk menguji objek kecil, lalu bandingkan FPS aktual dari posisi kamera yang sama. Jika jaringan yang membatasi, ukur dengan Ethernet.
- `auto` memakai CUDA jika paket PyTorch yang terpasang mendukungnya. Perintah setup memasang paket CPU. Untuk laptop dengan GPU kompatibel, pasang pasangan PyTorch/torchvision untuk CUDA ke lingkungan yang sama dan pilih `-Device 0`. Tidak ada jaminan angka FPS sebelum kamera, jaringan, dan laptop diuji bersama.
- Bobot bawaan COCO menampilkan motor, mobil, dan kendaraan berat. Van tidak punya kelas tersendiri; dashboard menunjukkan `—`. Identitas track dan jumlah kendaraan aktif adalah keluaran model. Untuk membuktikan akurasi di lokasi, bandingkan hasil dengan anotasi manual atas rekaman dari sudut dan cahaya yang sama.
- Model, konfigurasi tracking, pencatatan interval, dan kalibrasi lalu lintas tetap memakai komponen `src` dan `configs` yang sudah ada. Prosedur kamera ini terpisah dari ESP32 dan jalur pengukuran LAeq.

## Hasil uji lokal

Pada satu pembacaan webcam laptop 640×480 dengan YOLO11n ukuran 320 di CPU, dashboard menerima 11,3 FPS dan menyelesaikan 10,6 FPS deteksi. Frame JPEG diterima lewat endpoint live. Foto bus asli yang diuji terpisah terdeteksi sebagai `heavy_vehicle`. Semua 30 tes Traffic CV lulus. Pengukuran ini belum mencakup kamera dan jaringan Pi 3 B.
