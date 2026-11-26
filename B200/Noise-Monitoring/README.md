# SUARA Noise Monitoring di Windows

Dari root repo, buka PowerShell dan jalankan:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File ".\B200\Noise-Monitoring\Install-DesktopShortcuts.ps1" -StartMonitor
```

**SUARA Pantau Data** langsung membuka tabel `dev_001`. Biarkan jendelanya terbuka. Monitor mengecek InfluxDB lewat sumber data Grafana setiap 30 detik, mencari titik terakhir dalam 24 jam, dan menyimpan tabel terakhir di jendela jika query berikutnya gagal. Setiap parameter menampilkan waktu pengukurannya sendiri.

| Perubahan status | Bunyi | Arti |
| --- | --- | --- |
| Aktif | Nada naik | Ada pengukuran dalam 150 detik terakhir |
| Data berhenti | Nada turun | Query berhasil, tetapi tidak ada pengukuran dalam 150 detik terakhir |
| Server tidak dapat dicek | Tiga bunyi pendek | Query ke Grafana atau InfluxDB gagal |

Alarm hanya berbunyi saat status berubah. Gunakan `-TestSound` pada `SUARA-Cek-Data.ps1` untuk mencoba ketiga bunyi atau `-Once` untuk membaca satu kali. Tekan **Ctrl+C** untuk menghentikan monitor.

**SUARA Noise Monitoring** membuka panel untuk Grafana, InfluxDB, SSH, pembacaan paket, dan diagnostik mikrofon. Untuk pembacaan MQTT langsung, masukkan IP Raspberry Pi saat ini pada panel tersebut. Nilai pengali kalibrasi dapat diperiksa lewat log diagnostik atau frame USB. Kolom `calib_mode` pada tabel adalah status mode.

**SUARA Ukur 1 Jam** tersedia langsung di desktop atau lewat tombol **Ukur 1 jam** di aplikasi. Nyalakan Pi dan ESP32, lalu biarkan jendela tetap terbuka. Timer mulai dari timestamp kiriman Streaming kedua yang baru setelah shortcut dibuka, dengan jarak 40–90 detik. Setelah satu jam, monitor menampilkan jumlah menit yang berisi data dan tautan Grafana untuk rentang absolut sesi. Jika kiriman berhenti di tengah sesi, jam selesai tetap sama sehingga jeda tetap terlihat. Gunakan `-StartMeasurement` saat memasang shortcut untuk langsung membuka pengukuran.

Grafana membuka rentang satu jam dengan refresh satu menit. Jika tampilan lima menit kosong, bandingkan timestamp terakhir di monitor dengan rentang Grafana. Bila timestamp berhenti maju, periksa MQTT dan log Telegraf di Pi. [Grafana Noise Monitoring](http://20.2.80.237:3000/d/adt24kk/noise-monitoring?orgId=1&from=now-1h&to=now&timezone=browser&var-pilih_perangkat=dev_001&refresh=1m)
