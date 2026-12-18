# Simulasi Wokwi PoC SONOMETRI (ESP32-S3 + OLED 128x64 + Filterbank 31-Pita IEC 61260-1)

Simulasi ini menjalankan **mesin DSP asli** dari firmware PoC SONOMETRI (`HPF Butterworth orde-4 14 Hz`, `Pembobotan A IEC 61672-1 4-SOS`, `DC-Blocker 2 Hz`, `Anti-Aliasing Elliptic orde-8`, dan `Filterbank 1/3-Oktaf Time-Domain Base-2 31 pita 20 Hz sampai 20 kHz` dalam `1.872 byte` SRAM) langsung di atas **ESP32-S3** dengan tampilan **OLED 128x64 I2C (`SDA=GPIO47`, `SCL=GPIO21`, `0x3C`)** yang persis sama dengan alat fisik `Node-1`.

## Kontrol Interaktif di Wokwi
1. **Tombol Biru (`TONE`, `GPIO12`)**: ganti sumber sinyal sintetis 48 kHz yang masuk ke rantai DSP secara real-time:
   - `1000 Hz` (uji acuan 1 kHz: `LAeq = LZeq`, pita puncak tepat di `1000 Hz`)
   - `180 Hz` (uji batas pita `160 Hz` / `200 Hz`)
   - `63 Hz` (uji frekuensi rendah: tampak jelas redaman bobot A `-26,2 dB` antara `LAeq` vs `LZeq`)
   - `2000 Hz` (pita puncak `2000 Hz`)
   - `8000 Hz` (pita puncak `8000 Hz`)
   - `20000 Hz` (uji pita ke-31)
   - `Pink Noise` (uji kerataan 22 pita Z-weighted)
2. **Tombol Kuning (`PAGE`, `GPIO13`)**: ganti tampilan OLED **Halaman 1** (`LAEQ`, `LZEQ`, `F`, `Node-1`, lokasi) <-> **Halaman 2** (`22 batang 63 Hz - 8 kHz` dalam `dBZ`).
3. **Potensiometer (`SPL 45-100 dB`, `GPIO4`)**: atur level bunyi simulasi dari `45 dB SPL` sampai `100 dB SPL`.

## Cara Membuka di Internet (Wokwi Web Browser - 30 Detik)
1. Buka **https://wokwi.com/projects/new/esp32-s3** di browser.
2. Salin isi [`sketch.ino`](sketch.ino) ke tab `sketch.ino` di Wokwi.
3. Klik tab **`diagram.json`** di Wokwi, ganti isinya dengan [`diagram.json`](diagram.json).
4. Tekan tombol **Play (hijau)** untuk menjalankan simulasi langsung di browser!
5. Untuk mendapatkan link permanen yang bisa dibagikan ke dosen penguji/teman (`https://wokwi.com/projects/...`), klik tombol **Save** (login Google/GitHub) lalu klik **Share** -> salin link publiknya.
