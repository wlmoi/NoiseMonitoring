# SONOMETRI B200 (Release Kurasi Final - Universal 3 Node)

Folder ini berisi paket rilis final **SONOMETRI ESP32-S3-WROOM-1-N16R8** yang sudah terverifikasi live pada hardware (`Node-1`, `Node-2`, siap untuk `Node-3`) serta cloud produksi `https://sonometri.vercel.app`.

## Isi Folder
- `howto.md` : **Panduan End-to-End Lengkap (Arduino IDE 2.x & VS Code 1-Klik)** untuk `Node-1`, `Node-2`, dan `Node-3`, termasuk wiring, pengaturan `Tools`, perintah Serial CLI, format CSV Excel, dan troubleshooting.
- `upload_sonometri.ps1` : Skrip 1-klik compile & upload via PowerShell / Terminal VS Code (mendukung `-FlashOnly` untuk upload cepat ~15 detik tanpa compile ulang ke Node-2 & Node-3).
- `PANDUAN_LENGKAP_SONOMETRI_B200.pdf` : Dokumentasi teknis lengkap (DSP, validasi, kalibrasi, memori, wiring).
- `SONOMETRI_FINAL/` : Folder sketch Arduino siap buka & flash langsung (`SONOMETRI_FINAL.ino` + 13 file `.h`, **0 library eksternal**, dilengkapi komentar `[FLOWCHART 0..3]`).

## Ringkasan Konfigurasi Final
- **DSP**: 48 kHz I2S0 (`16x256` DMA = 32 KB), HPF Orde-5 `14 Hz` (toggleable, default `OFF` / `kEnableHpfOrder5 = false`), Filterbank 31 pita 1/3-oktaf Orde-6 IEC 61260-1 (`20 Hz` sampai `20 kHz`), Kalibrasi `Layer1po = -25.58 dB` + `Layer2` 31 pita, jendela 2 detik (`96.000` sampel), snapshot OLED 10 detik serempak (`:00, :10, :20, :30, :40, :50`), rekap 60 detik batas UTC `:00`.
- **OLED 3 Halaman**: `0-19s` Octave Band linear `25, 40, 55, 70, 85, 100 dB` (`dB` atas, `Hz` ujung kanan X), `20-39s` `LAEQ` & `LZEQ` sama besar, `40-59s` Concept C Zero-Heat (`FREQ: <STATUS>` & `TIME: <STATUS>`).
- **CSV & Cloud 3 Node**: Format CSV 31 pita siap olah Excel (`timestamp_utc` = `YYYY-MM-DD HH:MM:00`), auto-rotasi LittleFS saat `88%` penuh (`~16` sampai `17 hari` lokal), upload bertahap (`Node-1: +1s`, `Node-2: +4s`, `Node-3: +7s`) ke `https://sonometri.vercel.app/api/ingest`, dan antrean offline persisten Flash.
