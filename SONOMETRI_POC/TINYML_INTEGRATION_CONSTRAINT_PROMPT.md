# Constraint Prompting: Integrasi TinyML ke Firmware PoC SUARA ESP32-S3 V7

Gunakan blok prompt di bawah ini secara utuh saat melatih atau mengintegrasikan model TinyML (TensorFlow Lite Micro INT8) ke firmware PoC agar 100% menyatu dengan DSP murni yang sudah tervalidasi tanpa merusak metrologi IEC, kalibrasi, atau jadwal OLED.

---

## Prompt Siap Pakai (Copy-Paste)

```text
PERAN & TUJUAN:
Kamu bertugas mengintegrasikan model TinyML (TensorFlow Lite Micro INT8) untuk klasifikasi jenis suara lingkungan ke firmware ESP32-S3 PoC `SONOMETRI_POC/firmware/SUARA_ESP32S3_V7/`.

BATASAN KERAS (HARD CONSTRAINTS - WAJIB DIPATUHI):
1. DSP MURNI SUDAH FINAL DAN READ-ONLY (DILARANG DIUBAH):
   - JANGAN mengubah file `calibration_layers.h`, `oct31_coeffs_gen.h`, `oct31_filterbank.h`, dan `acoustic_dsp.h`.
   - JANGAN menambah atau mengubah HPF Orde-5 (`fc = 14 Hz`), filter bank 31 pita 1/3 oktaf (`20 Hz..20 kHz`), `Layer1po = -26.00 dB`, `Layer2_20Hz..Layer2_20000Hz`, maupun sintesis `LAeq` / `LZeq`.
   - JANGAN membaca I2S DMA secara terpisah dan JANGAN menambahkan ekstraksi fitur audio baru (DILARANG menambah FFT, STFT, atau MFCC terpisah).

2. KONTRAK FITUR MASUKAN (EXACT INPUT TENSOR):
   - Model TinyML WAJIB hanya memakai fitur yang SUDAH dihasilkan DSP setiap jendela 2 detik (`96.000` sampel @ 48 kHz) dalam struct `suara_tinyml::TinyMlInputFrame` di `tinyml_classifier.h`:
     * `oct31_db[31]` : vektor 31 pita 1/3 oktaf terkalibrasi (`20 Hz .. 20 kHz`, satuan dB SPL)
     * `laeq_2s_db`   : level ekuivalen berbobot A (2 detik)
     * `lzeq_2s_db`   : level ekuivalen berbobot Z (2 detik)
     * `dominant_hz`  : frekuensi dominan berbobot A (Hz)
     * `lf_ratio_db`  : rasio frekuensi rendah (`LCeq - LAeq`)
     * `crest_db`     : crest factor (`LCpeak - LCeq`)
   - Bentuk tensor masukan model yang disarankan: `[1, 31]` (spektrum 31 pita terkalibrasi saja, atau `[1, 36]` bila menyertakan 5 fitur skalar di atas), dengan normalisasi standar `(x - mean) / std` sebelum kuantisasi INT8.
   - Boleh menumpuk ring buffer konteks temporal maksimal `N = 5` frame (`5 x 2 detik = 10 detik`, tensor `[1, 5, 31]`) secara murni dari `TinyMlInputFrame` yang masuk.

3. SATU TITIK INTEGRASI & KONTRAK KELUARAN:
   - Semua kode inferensi TinyML WAJIB masuk hanya lewat `tinyml_classifier.h` (dan file bobot baru misal `tinyml_model_data.h` berisi array `alignas(16) const unsigned char g_model_tflite[]`).
   - Fungsi `suara_tinyml::dspStep7_ClassifySoundTinyMl(const TinyMlInputFrame& in, TinyMlResult& out)` WAJIB mengisi:
     * `out.label` (maksimal 19 karakter ASCII huruf besar agar pas di OLED 128x64)
     * `out.confidence_pct` (`0.0f` sampai `100.0f`)
     * `out.infer_us` (waktu inferensi dalam mikrodetik)
     * `out.model_loaded = true` (jika FlatBuffer `.tflite` valid dan aktif)
     * `out.valid = true`
   - JANGAN mengubah jadwal 3 halaman OLED berbasis detik UTC (`00..19` Octave Band, `20..39` LAeq/LZeq/Battery/Loc/UTC/Node, `40..59` Klasifikasi Suara). Halaman 40..59 sudah otomatis membaca `g_sound_class`.

4. ANGGARAN RESOURCE & REAL-TIME ESP32-S3:
   - Arsitektur model: MLP / 1D-CNN ringan INT8 (<= 64 KB ukuran model Flash, tensor arena <= 64 KB ditempatkan di PSRAM atau internal static buffer).
   - Latensi inferensi WAJIB `< 20 ms` per jendela 2 detik (`96.000` sampel) agar Core 1 (`audioDspTask`) tidak pernah mengalami `I2S DMA overrun` (`overruns == 0`). Jika latensi > 15 ms, pindahkan eksekusi inferensi ke task khusus di Core 0 (prioritas <= 2) melalui queue non-blocking berukuran 1.
   - DILARANG memakai operasi `double` 64-bit di hot loop Core 1 (ESP32-S3 hanya memiliki FPU hardware 32-bit `float`).
   - Wajib memiliki fallback aman: jika alokasi tensor arena gagal atau model korup, kembalikan `out.model_loaded = false` dan tetap jalankan klasifikasi dasar DSP tanpa crash/reboot.

5. VERIFIKASI WAJIB SEBELUM SELESAI:
   - Kompilasi sukses dengan FQBN ESP32-S3 N16R8 (`OPI PSRAM`, `app3M_fat9M_16MB`), Flash terpakai < 60%, free SRAM > 80 KB.
   - Uji live pada hardware (`COM11`): `overruns == 0`, detik jam UTC di OLED tidak loncat (`00..59`), `20 Hz` tetap tertekan normal, dan halaman OLED detik `40..59` menampilkan label kelas + `TINYML`.
```
