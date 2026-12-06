# SONOMETRI V7 — Raspberry Pi 4 Standalone Node (`sonometri-rpi4-01` / `2_rpi4`)

Node pemantau kebisingan kedua yang berjalan **100% mandiri langsung di Raspberry Pi 4** (tanpa ESP32, tanpa USB bridge!) dan terhubung end-to-end ke dashboard cloud yang sama: **https://sonometri.vercel.app/**.

## Fitur Lengkap (100% Paritas dengan Node 1 ESP32-S3)
- **Sensor I2S Native (`INMP441` 48 kHz 24-bit):** Menggunakan overlay kernel bawaan Raspberry Pi OS Bookworm (`dtoverlay=googlevoicehat-soundcard`) — zero DKMS compile! Otomatis fallback ke **USB Microphone** jika tidak ada I2S.
- **Mesin DSP IEC 61672-1 Kelas 1 & IEC 61260-1 (`sonometri_dsp.py`):** Koefisien SOS Biquad identik 1:1 dengan `ESP32/arduino/SUARA_ESP32S3_V7/acoustic_dsp.h` (HPF 14 Hz, Bobot A/C/Z, Fast 125 ms, `L10/L50/L90`, Filterbank 20–63 Hz FP64 stateful kontinu tanpa bug reset 1 detik, FFT 4096 titik, 31 pita 1/3 oktaf, 96 bin FFT, 64 titik gelombang).
- **Layar OLED 1.3" SH1106 (`oled_sh1106.py`):** Deteksi otomatis pada I2C1 (`GPIO2/GPIO3`, alamat `0x3C`); tetap berjalan normal secara headless bila OLED tidak dipasang.
- **Lokasi Otomatis Tanpa GPS (`wifi_wps.py`):** Memindai BSSID Wi-Fi sekitar via `nmcli` / `iw` dan mengirim `wifi_aps` ke 5-Tier Hybrid Location Resolver di Vercel.
- **Penyimpanan Lokal 62 Hari + Backfill Otomatis (`storage_local.py`):** SQLite WAL lokal menyimpan hingga 62 hari dan otomatis mengirim ulang rekaman tertunda saat internet pulih.
- **Kirim Langsung ke Web Saat Ini (`sonometri_node.py`):** Mengirim `device_id = "sonometri-rpi4-01"` dan `source_mode = "2_rpi4"` ke `https://sonometri.vercel.app/api/ingest`, mendukung mode live `1 detik` (`--batch 1`) maupun hemat kuota Vercel (`--batch 5`).

## Instalasi 1 Perintah di Raspberry Pi 4
1. Pasang kabel **INMP441** (dan opsional **OLED SH1106**) sesuai [`pinplanning.md`](pinplanning.md).
2. Salin folder `Rpi4/` ini ke Raspberry Pi 4 (atau `git clone https://github.com/wlmoi/NoiseMonitoring.git && cd NoiseMonitoring/Rpi4`).
3. Jalankan installer:
   ```bash
   sudo bash setup_rpi4.sh
   sudo reboot
   ```
4. Cek log live setelah reboot:
   ```bash
   journalctl -u sonometri-rpi4 -f
   ```
5. Buka **https://sonometri.vercel.app/** dan pilih **`Node 2: Raspberry Pi 4 (2_rpi4)`** pada pemilih node!

## Perintah Uji Cepat (Tanpa Perlu Reboot / Mode Simulasi)
```bash
# 1. Verifikasi akurasi matematis DSP (1 kHz 94.0 dB SPL -> galat < 0.05 dB)
python3 sonometri_node.py --selftest

# 2. Uji kirim simulasi ke web cloud lokal/produksi (Ctrl+C untuk berhenti)
python3 sonometri_node.py --input sim --batch 1
```
