# B200 Traffic Monitoring

Satu dashboard Streamlit untuk replay rekaman beranotasi, pemeriksaan data per frame, uji foto dengan YOLO11n, dan penjelasan kamera serta arsitektur. Hasil replay berasal dari pengujian nyata tiga menit. Feed perangkat hanya muncul bila operator mengonfigurasi URL feed sendiri.

## Jalankan lokal

Jalankan dari folder `B200/Traffic-CV/dashboard` dengan Python 3.11 dan lingkungan virtual terpisah:

```powershell
py -3.11 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe -m streamlit run app.py --server.address 127.0.0.1 --server.port 8513
```

Simpan video beranotasi sebagai `data/annotated.mp4` atau set `B200_REPLAY_VIDEO` ke URL HTTPS langsung untuk MP4 yang sama. Repo menyimpan CSV/JSON hasil pengujian. File video lokal diabaikan oleh Git. Model foto menggunakan `../models/yolo11n.pt`.

## Akses online

Untuk preview sementara dari komputer ini, jalankan `cloudflared tunnel --url http://127.0.0.1:8513 --protocol http2` dan buka alamat HTTPS yang dicetak. Tautan bergantung pada proses Streamlit, tunnel, dan komputer yang tetap aktif.

Untuk hosting terkelola, siapkan VM/container Python atau gunakan Streamlit Community Cloud dengan repo/branch yang dapat diakses akun GitHub kamu. Entry point adalah `B200/Traffic-CV/dashboard/app.py`. Gunakan Python 3.11 serta `requirements.txt` dan `packages.txt` di direktori entry point. Sediakan MP4 beranotasi melalui URL HTTPS yang mendukung byte-range dan atur `B200_REPLAY_VIDEO` pada lingkungan server. Pada Community Cloud, nilai itu juga dapat ditetapkan sebagai secret tingkat atas sehingga tersedia sebagai variabel lingkungan. Situs Community Cloud memerlukan koneksi akun GitHub dan kode yang sudah dipush.

Jika akan menampilkan feed yang memang diizinkan untuk pengunjung, atur `B200_LIVE_URL` ke URL HTTPS feed tersebut. Pengaturan ini opsional. Alur SSH perangkat lokal tetap dijelaskan di [Live Setup](../LIVE-SETUP.md). Lihat [README Traffic CV](../README.md) untuk detail data, model, pengukuran, dan validasi.

Branch deploy: `streamlit-b200`. Entry point: `B200/Traffic-CV/dashboard/app.py`. Pilih Python 3.11 agar Streamlit Cloud memakai wheel PyTorch CPU. MP4, data, dan bobot model sudah termasuk dalam branch ini.
