# SUARA B200 — Complete 20 Hz–20 kHz Third-Octave Validation Kit (120 s)

**Rilis v4: 31 tone 120 detik, 31 tone 10 detik, seluruh paket diagnostik v3, dan bukti FFT baru.** Untuk membuat WAV dengan MATLAB secara langsung, jalankan `RUN_120S.m`. Lihat bagian 10 untuk prosedur khusus versi 120 detik.

Project MATLAB dan WAV siap pakai untuk menguji rantai akuisisi mikrofon, termasuk INMP441, FFT, pemetaan 1/3 oktaf, dan anomali 1 kHz terbaca pada pita 1,6 kHz. Paket ini memisahkan verifikasi stimulus digital dari validasi akustik hardware.

## 1. Mulai di sini

1. Ekstrak ZIP seluruhnya, jangan menjalankan skrip dari dalam ZIP.
2. Buka folder project sebagai Current Folder MATLAB (disarankan R2020b atau lebih baru; tidak memerlukan toolbox tambahan).
3. Jalankan `RUN_ME.m`. Skrip menjalankan `validate_reference()` untuk membaca ulang 31 WAV, menghitung FFT, memeriksa frekuensi dominan dan pita 1/3 oktaf, dan menyimpan grafik serta CSV di `results/matlab_reference/`. Skrip juga menjalankan analisis rinci tone 1 kHz.
4. Lihat bukti FFT yang sudah dihitung dari file WAV aktual di `evidence/`. Tidak perlu MATLAB untuk membuka PNG dan CSV tersebut.
5. Untuk menguji alat, putar WAV dari laptop/speaker dan simpan rekaman PCM mentah dari mikrofon ke `recordings/`. Jangan gunakan WAV stimulus sebagai pengganti rekaman mikrofon.

## 2. Spesifikasi stimulus

| Parameter | Nilai |
| --- | --- |
| Frekuensi nominal | 20 Hz–20.000 Hz, 31 pita 1/3 oktaf |
| WAV | Mono signed PCM 16 bit, 48.000 sample/s |
| Level standar | Koefisien amplitudo 0,944060876 FS (−0,5 dBFS peak sinusoidal) |
| RMS steady-state | Sekitar −3,5103 dBFS, tanpa normalisasi rekaman |
| Durasi individual | 10 s |
| Fade in/out | 50 ms raised cosine |
| Sequence | 217 s, 31 × (5 s tone + 2 s silence) |
| Durasi long tone | 120 s untuk semua 31 pita di `wav/tones_120s/`; 5 file lama tetap tersedia di `wav/diagnostic/` |
| Frekuensi inti B200 | 63 Hz–8 kHz, 22 pita |

Nominal center tones: 20, 25, 31,5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000 Hz. Nama file `tone_31p5Hz_10s.wav` menggunakan p sebagai tanda desimal.

### Level tinggi dan pemutaran aman

WAV utama dibuat mendekati full scale, bukan level −18 dBFS dari paket sebelumnya. Kenaikan koefisien amplitudo nominal adalah 17,5 dB. Level puncak sampel aktual dapat lebih rendah karena fase sinus dan grid sampling; seluruh tone memiliki RMS steady-state sekitar −3,51 dBFS. Level digital tinggi **tidak menjamin SPL tinggi**, terlebih di 20 Hz dan 20 kHz. Speaker laptop mungkin sangat lemah di kedua ujung spektrum; jangan menaikkan volume untuk mengompensasi frekuensi yang tidak terdengar. Gunakan speaker/transduser dengan respons terukur, mulai dari volume rendah, naikkan bertahap, gunakan sound level meter referensi dan hindari paparan dekat telinga/headphone. Jangan memutar tone 120 detik dengan SPL tinggi tanpa pengendalian paparan. Bila mikrofon atau speaker mengalami clipping/distorsi, kurangi gain. Jangan gunakan output audio speaker untuk menyuplai pin mikrofon I2S.

## 3. Struktur project

```text
SUARA_B200_Complete_120s/
  RUN_120S.m
  VALIDATE_120S.m
  RUN_ME.m
  README.md
  band_definition.csv
  stimulus_manifest.csv
  sequence_schedule.csv
  validation_report.txt
  matlab/
    band_definition.m
    generate_stimuli.m
    validate_reference.m
    analyze_wav.m
    analyze_batch.m
    analyze_sequence.m
    pcm_to_wav.m
    self_test.m
  wav/tones_120s/     # 31 individual nominal tones, 120 s
  wav/tones/          # 31 individual nominal tones, 10 s
  wav/diagnostic/     # 12 diagnostic WAVs
  evidence/
    FFT_all_31.png
    individual_fft/   # 31 PNGs with full spectrum + peak zoom
    band_energy_matrix.png
    fft_validation.csv
  tools/generate_and_verify.py
  recordings/
  results/
```

CSV `stimulus_manifest.csv` mendefinisikan nama file, frekuensi target, durasi, jenis, level koefisien nominal (bukan SPL). CSV `sequence_schedule.csv` mendefinisikan waktu mulai/akhir tone relatif terhadap awal playback. `band_definition.csv` berisi batas pita eksak dan penanda rentang B200.

## 4. Bukti FFT dan kriteria lulus digital

Bukti dalam `evidence/` berasal dari membaca ulang PCM16 yang disimpan ke disk menggunakan Python NumPy/SciPy, bukan plot persamaan sinus yang diasumsikan benar. Setiap tone dianalisis dengan 4 s data steady-state, sehingga N=192.000 dan spacing bin FFT=0,25 Hz. Frekuensi nominal dipilih untuk coherent sampling (termasuk 31,5 Hz). FFT one-sided dikalibrasi ke amplitudo peak digital; energi dihitung dari spektrum one-sided dengan faktor yang sesuai. Tidak memakai zero padding pada bukti FFT. Seluruh WAV dicek format, jumlah sampel, dan tidak mengandung sampel full scale. CSV menyimpan SHA-256 setiap WAV untuk keterlacakan; untuk sequence, hash yang sama muncul per segmen.

Kriteria tone tunggal: galat puncak FFT ≤0,125 Hz (setengah bin), pita dominan sesuai target, ≥99,9% energi berada pada pita target, deviasi RMS terhadap target ≤0,02 dB, serta tidak ada full-scale clipping. Dual tone: kedua komponen target sesuai, energi gabungan ≥99,9%, RMS sesuai; silence: semua sampel nol. Sequence: 31 segmen aktif diperiksa dengan jendela 4 detik (0,5–4,5 s setelah awal masing-masing tone).

Hasil aktual ada di `validation_report.txt` dan `evidence/fft_validation.csv`: 43 WAV, 31 tone nominal, 31 segmen sequence, 73 baris validasi. MATLAB dapat mengulang pemeriksaan 31 tone utama dengan `validate_reference()`. Skrip MATLAB belum dieksekusi di lingkungan pembuat paket ini. Bukti yang disertakan dihasilkan oleh Python. Bila WAV diregenerasi melalui MATLAB, kuantisasi PCM dapat berbeda sangat kecil; hash bukti lama tidak lagi menjadi acuan file baru. Gunakan kembali validator MATLAB atau `tools/generate_and_verify.py` untuk membuat ulang WAV beserta bukti Python.

## 5. Metode 1/3 oktaf

Frekuensi tengah eksak menggunakan geometri base-10: fc = 1000 × 10^(n/10), n = −17 sampai 13; lower = fc × 10^(−0,05); upper = fc × 10^(0,05). WAV dibuat pada frekuensi nominal (misalnya 20.000 Hz, bukan 19.952,62 Hz) agar mudah diverifikasi terhadap label. Semua nominal berada di dalam pita eksaknya. Batas pita 20 kHz sekitar 17,78–22,39 kHz, di bawah Nyquist 24 kHz pada Fs=48 kHz.

Metode ini mengintegrasikan energi FFT/PSD pada interval [lower, upper). Ini cocok untuk diagnosis pemetaan pita dan verifikasi digital, bukan bukti kepatuhan respons filter bank IEC 61260-1:2014. Untuk klaim IEC perlu pengujian toleransi filter dan instrumen. A-weighting di skrip analisis adalah pendekatan frekuensi-domain, bukan sertifikasi SLM.

## 6. Pengujian alat aktual

### A. Setup

- Tetapkan sample rate akuisisi perangkat, sample rate playback, format slot I2S, jumlah kanal, dan valid bits. Catat Fs aktual (ukur LRCLK/WS atau jumlah sampel per detik dengan referensi waktu independen), jangan menyalin Fs nominal tanpa verifikasi.
- Periksa sambungan, solder, L/R selection, power, ground, dan potensi short circuit dalam kondisi daya dimatikan. Nonaktifkan AGC, noise suppression, equalizer, spatial audio, dan peningkat volume bila memungkinkan. Catat yang tidak bisa dinonaktifkan.
- Gunakan jarak serta orientasi sumber yang tetap, lingkungan tenang, dan SLM referensi. Ukur background noise menggunakan silence. Pastikan rekaman tidak dinormalisasi dan data PCM mentah dipertahankan.
- Mulai level pemutaran rendah, lalu gunakan level step −30, −18, −12, −6 dBFS (di `wav/diagnostic/`) dan akhirnya tone utama −0,5 dBFS jika tidak clipping dan SPL aman. Jangan menyamakan level digital dengan SPL.

### B. Pengujian individual

Jalankan 1 kHz terlebih dahulu, lalu 1,6 kHz, 4 kHz, dan frekuensi lain. Rekam sedikit lebih lama daripada playback dan simpan bagian steady-state atau trim awal/akhir saat analisis.

```matlab
addpath('matlab');
R = analyze_wav('recordings/capture_1k.wav', 1000, 1, [1 1]);
```

Argumen: file WAV rekaman, frekuensi target (Hz), channel MATLAB (1-based), trim awal/akhir (detik). Output `results/`: ringkasan CSV, tabel energi tiap pita, dan grafik time domain (dengan sine fit), PSD/FFT, serta 1/3 oktaf. Default level dilaporkan dalam dBFS; tidak mengklaim dB SPL. Parameter opsional kelima adalah folder output, keenam offset kalibrasi (jika diukur independen).

Untuk batch, beri nama rekaman persis seperti basename WAV stimulus (misalnya `recordings/tone_01000Hz_10s.wav`), kemudian:

```matlab
summary = analyze_batch(1, [1 1]);
```

File yang belum direkam dilaporkan sebagai missing, tidak diganti stimulus.

### C. Sequence

Putar `wav/diagnostic/sequence_all_bands_217s.wav` sembari merekam terus-menerus. Catat offset waktu playback relatif awal rekaman. Contoh jika playback mulai 2,35 s setelah rekaman mulai:

```matlab
summary = analyze_sequence('recordings/sequence_capture.wav', 2.35, 1);
```

Offset harus ditentukan dari catatan waktu atau waveform. Tidak ada sinkronisasi otomatis; drift clock atau gap data dapat menggeser segmen. Output segmen dan ringkasan ada di `results/sequence/`.

### D. PCM I2S ke WAV

Contoh hanya untuk signed PCM24 left-justified pada signed 32-bit word dengan 8 padding bit LSB, little-endian, mono:

```matlab
pcm_to_wav('recordings/capture.bin', 'recordings/capture_1k.wav', 48000, 24, 8);
```

Jika data right-justified, gunakan shift 0 hanya jika benar-benar sesuai format. Untuk TXT/CSV gunakan satu signed integer per baris tanpa header. Jangan menggunakan asumsi 48 kHz atau shift 8 tanpa memeriksa driver. Data stereo/interleaved perlu dipisah dahulu. Konversi tidak menormalisasi amplitudo.

### E. Kalibrasi dan penilaian

Gunakan kalibrator akustik yang sesuai dengan coupling mikrofon, atau SLM referensi dengan setup yang terdokumentasi. Offset SPL = level referensi (dB SPL) − RMS digital (dBFS). Offset tunggal tidak mengoreksi respons frekuensi speaker/mikrofon. Untuk B200, uji 63–8000 Hz sebagai rentang utama dan verifikasi akurasi terhadap instrumen referensi; jangan mengklaim akurasi ±3 dBA hanya karena FFT benar. Di bawah 63 Hz dan di atas 8 kHz adalah diagnostik tambahan. Pada 20 kHz, respon INMP441 dan speaker harus diperiksa pada datasheet dan pengukuran independen. Tidak terdengarnya 20 kHz tidak menunjukkan WAV rusak.

## 7. Diagnosis anomali

| Observasi | Pemeriksaan berikutnya |
| --- | --- |
| Tone 1 kHz, peak FFT rekaman 1,6 kHz | Ukur sample rate aktual, WS/LRCLK, jumlah sampel dan pengaturan header WAV. Jika Fs analisis/Fs aktual = 1,6, seluruh tone akan bergeser dengan faktor yang sama. |
| FFT 1 kHz benar tetapi pita 1,6 kHz dominan | Periksa batas pita, indeks, pemetaan nominal vs eksak, dan skala frekuensi FFT. |
| Time domain tidak sinusoidal | Periksa bit alignment, signedness, word/slot width, data drop, clipping, suplai dan sambungan hardware. |
| Energi tinggi dekat 20 kHz ketika silence | Bandingkan rekaman silence, noise elektronik, interferensi, aliasing, dan format PCM. |
| Energi tinggi saat 20 kHz diputar | Bedakan respons speaker, noise/harmonik, alias, respons sensor dan level akustik aktual. Gunakan referensi eksternal. |
| Tone rendah hampir tidak terukur | Pastikan sumber benar-benar menghasilkan frekuensi tersebut; periksa respons speaker/mikrofon dan background noise. |

Indikator `DIGITAL_CHECK_OK` pada analisis capture hanya menandakan pemeriksaan frekuensi/pita/waveform digital sederhana terpenuhi, bukan validasi SPL. Sine fit <95%, frekuensi meleset >1%, atau full-scale clipping memicu flag diagnostik. Bila sample rate tidak memuat keseluruhan pita, pita ditandai tidak valid dan tidak digunakan untuk klaim respons.

## 8. Regenerasi dan self-test

```matlab
addpath('matlab');
self_test();          % 1 kHz, header Fs salah -> 1,6 kHz, 20 kHz, silence
generate_stimuli();   % opsional, menimpa WAV yang bernama sama
validate_reference();
```

Alternatif reproducible Python (Python 3, numpy, scipy, matplotlib):

```bash
python -m pip install numpy scipy matplotlib
python tools/generate_and_verify.py
```

Simpan data pengukuran asli, catatan setup, dan hasil validasi terpisah dari reference. Jangan mengubah sample rate, amplitudo, atau isi rekaman tanpa mencatat transformasi. Tidak ada hasil uji hardware yang direkayasa dalam paket ini.

## 9. Advanced validation extension (v3)

Tiga peningkatan ditambahkan tanpa mengubah 43 WAV asli atau bukti FFT aslinya. Semua 31 tone utama 20 Hz–20 kHz tetap −0,5 dBFS nominal peak. **Jangan memutar fixture sintetis**; beberapa sengaja clipping atau salah sample rate. Level tinggi hanya untuk pengujian terkontrol, bukan pemutaran pada volume maksimum.

### 9.1 Advanced diagnostic stimuli

Enam WAV tambahan (6 s, 48 kHz, PCM16 mono, −0,5 dBFS nominal, fade 50 ms) terdapat di `wav/advanced/`. Pita yang diharapkan ditentukan oleh batas eksak, bukan pembulatan nominal:

| Tone (Hz) | Expected nominal band (Hz) | Batas yang diperiksa |
|---:|---:|---:|
| 1100 | 1000 | 1122,02 Hz |
| 1140 | 1250 | 1122,02 Hz |
| 1390 | 1250 | 1412,54 Hz |
| 1440 | 1600 | 1412,54 Hz |
| 17500 | 16000 | 17782,79 Hz |
| 18100 | 20000 | 17782,79 Hz |

`fixtures/` berisi enam rekaman **sintetis**, bukan data INMP441. `wrong_clock_1k_as_1600.wav` dibentuk dari sinus 1 kHz pada 30 ksample/s, tetapi diberi header 48 kHz, sehingga FFT membaca 1,6 kHz. Fixture lain: clean, clipping, harmonisa 3 kHz, interferensi 19 kHz, dan zero signal. `fixture_manifest.csv` memuat status yang diharapkan. `evidence/advanced/` memuat FFT aktual, SHA-256, tabel `summary.csv`, dan `report.html` hasil 12 pengujian regresi. Tidak ada fixture yang dimasukkan ke folder `recordings/`.

### 9.2 Validasi stimulus vs mikrofon

1. Putar WAV individual dari `wav/tones/`; gunakan volume terkontrol, mulai rendah. Pertahankan posisi sumber, jarak, gain, dan kondisi ruangan. Ukur SPL dengan alat referensi bila tersedia. Jangan menaikkan volume untuk mengejar frekuensi 20 Hz atau 20 kHz yang tidak terdengar.
2. Simpan rekaman DUT di `recordings/dut/` dan, bila tersedia, WAV mikrofon referensi di `recordings/reference/`. Gunakan basename yang sama dengan stimulus. Jangan menormalisasi PCM atau menyalin WAV stimulus sebagai rekaman.
3. Edit `capture_plan.csv` (31 baris). `Start_s` dan `Duration_s` mendefinisikan jendela steady-state yang berlaku pada kedua rekaman dalam satu baris; trim/selaraskan kedua rekaman dahulu bila onset berbeda. Default 1–5 s. Isi `DUT_MeasuredFs_Hz` / `REF_MeasuredFs_Hz` **hanya** bila sample clock sudah diukur secara independen. Kolom kosong berarti memakai header WAV. Jangan mengoreksi sample rate hanya agar FFT cocok.
4. Jalankan MATLAB `RUN_ADVANCED` untuk validasi regresi dan audit rekaman. Hasil CSV terpisah di `results/matlab_advanced/` dan `results/matlab_capture/`. Untuk analisis detail waveform, sine fit, PSD dan grafik per rekaman, gunakan `analyze_wav` sebelumnya (menggunakan header Fs).
5. Untuk laporan HTML, jalankan dari folder project:

```bash
python -m pip install -r requirements.txt
python tools/advanced_validation.py verify
python tools/advanced_validation.py capture
```

`results/capture_audit/report.html` dan `summary.csv` memuat status setiap DUT/REF, peak FFT, galat frekuensi, pita dominan, RMS dBFS, sine-fit, near-clipping, DC, energi >16 kHz, dan delta level DUT−REF dalam dBFS. Grafik FFT tersedia untuk 12 rekaman pertama yang tersedia; seluruh rekaman tetap dianalisis di CSV. Untuk regenerasi enam stimulus dan enam fixture: `python tools/advanced_validation.py generate`. Untuk membuktikan 31 WAV asli gunakan `validate_reference()` atau bukti lama yang disertakan. Regenerasi file dapat mengubah hash bukti lama.

### 9.3 Kriteria dan interpretasi laporan

| Status | Arti |
|---|---|
| TONE_OK | Galat peak FFT ≤1%, pita dominan benar, near-clip 0%, sine fit ≥95% |
| FREQUENCY_MISMATCH | Galat frekuensi >1% atau pita salah |
| CLIPPING | Ada sampel dengan abs(PCM) ≥0,999 FS (indikasi near-clipping) |
| DISTORTION_OR_INTERFERENCE | Sine-fit <95% meskipun frekuensi/pita cocok |
| NO_SIGNAL | RMS AC ≤1e−10 FS (nol praktis, bukan batas noise akustik) |
| BAND_UNAVAILABLE | Pita target tidak seluruhnya di bawah Nyquist |
| NOT_TESTED | Rekaman belum diberikan |
| INPUT_ERROR | Format atau parameter jendela tidak valid |

FFT menggunakan Hann pada jendela steady-state 4 s (0,25 Hz pada 48 kHz), penjumlahan energi spektrum satu sisi, dan fit sinus pada subset 1 s. Untuk stimulus batas pita, kriteria regresi tambahan: galat peak ≤0,125 Hz, energi pita ≥99,9%, RMS sesuai ±0,02 dB. Untuk fixture, kriteria adalah kesesuaian flag. Sine fit bukan THD tersertifikasi; residu mencakup noise dan distorsi. Energi HF bukan otomatis gangguan ketika stimulus memang frekuensi tinggi. TONE_OK hanya menunjukkan konsistensi digital, bukan akurasi SPL. Delta dBFS antarperangkat **bukan** galat dB SPL karena sensitivitas dan gain berbeda; kalibrasi independen dibutuhkan. Untuk evaluasi B200 tetap gunakan rentang 63 Hz–8 kHz dan pengukuran acuan.

### Status verifikasi v3

- 43 WAV asli dipertahankan; 6 stimulus tambahan, 6 fixture sintetis terpisah.
- 12/12 kasus advanced telah diuji terhadap WAV tersimpan menggunakan Python; bukti aktual di `evidence/advanced/`.
- Audit capture kosong menghasilkan 31 baris NOT_TESTED untuk DUT dan referensi, tanpa data pengukuran fiktif.
- Skrip MATLAB baru belum dieksekusi karena MATLAB tidak tersedia di lingkungan pembuatan paket. Validasi akustik hardware belum dilakukan.


## 10. Rilis v4 — seluruh 31 frekuensi berdurasi 120 detik

### 10.1 Menghasilkan WAV langsung dari MATLAB

Buka folder project sebagai Current Folder MATLAB (R2020b atau lebih baru), lalu jalankan:

```matlab
RUN_120S
```

Skrip memanggil `matlab/generate_long_tones.m` dan `matlab/validate_long_tones.m`. Seluruh 31 file di `wav/tones_120s/` ditimpa oleh hasil `audiowrite` MATLAB dengan PCM16 signed, mono, 48 kHz, 120 s tepat (5.760.000 sampel per file), amplitudo sinus −0,5 dBFS nominal dan fade raised cosine 50 ms di kedua ujung. Tidak memerlukan toolbox tambahan. Untuk memvalidasi WAV tanpa menimpa, jalankan `VALIDATE_120S`. Grafik dan CSV MATLAB disimpan di `results/matlab_long_120s/`.

**Provenance:** MATLAB tidak tersedia saat paket ini dibuat. WAV 120 detik siap pakai yang disertakan dibuat menggunakan implementasi Python ekuivalen dari algoritma MATLAB. Skrip MATLAB disertakan tetapi belum diuji melalui runtime MATLAB. Bukti FFT yang sudah ada dihitung dari PCM16 aktual menggunakan Python. Setelah regenerasi di MATLAB, SHA-256 lama dapat berbeda; buat ulang bukti dengan `python tools/long_tones_verify.py` (tanpa `--generate`) untuk membaca WAV baru dan memperbarui manifest, laporan, dan grafik tanpa menimpa audio.

### 10.2 Bukti dan kriteria validasi

- `long_stimulus_manifest.csv`: 31 file, durasi, metadata PCM, level peak terukur, jumlah clipping, SHA-256, dan status kontinuitas.
- `evidence/long_120s/fft_validation_120s.csv`: 93 pemeriksaan FFT (3 jendela steady-state per file).
- `evidence/long_120s/FFT_all_31_120s.png`: spektrum aktual semua 31 WAV, jendela tengah.
- `evidence/long_120s/band_energy_matrix_120s.png`: matriks energi relatif pita 1/3 oktaf.
- `evidence/long_120s/validation_report_120s.txt`: ringkasan numerik.

Jendela FFT: 1–5, 58–62, dan 115–119 detik. Setiap jendela 192.000 sampel, bin 0,25 Hz, tanpa zero padding. Kriteria: galat peak ≤0,125 Hz, pita dominan sesuai, energi pita target ≥99,9%, RMS steady-state −3,5103 dBFS ±0,02 dB, dan tidak ada sampel full-scale. Python juga memeriksa kontinuitas RMS pada setiap blok 1 detik, dengan toleransi ±0,3 dB pada blok pertama/terakhir karena fade. Hasil: 93/93 FFT, 31/31 kontinuitas, 0 sampel clipping, galat peak maksimum 0 Hz pada resolusi FFT tersebut. Ini bukan pengukuran akustik atau sertifikasi IEC.

### 10.3 Prosedur pengujian 2 menit

1. Pilih file individual di `wav/tones_120s/`. Semua 31 frekuensi tersedia, termasuk 20 Hz, 31,5 Hz, 1 kHz, 1,6 kHz dan 20 kHz. Total waktu stimulus aktif adalah 62 menit, belum termasuk persiapan dan jeda. Tidak perlu menjalankan semuanya berturut-turut.
2. Mulai volume speaker rendah, ukur SPL dengan alat referensi dan tingkatkan secara terkontrol jika diperlukan. Jangan menaikkan volume untuk mengejar tone ekstrem yang tidak terdengar. Hindari paparan dekat telinga dan pemutaran panjang pada SPL tinggi.
3. Rekam PCM mikrofon selama playback. Periksa waveform dan FFT pada awal, tengah, akhir. Catat jarak, SPL referensi, sample rate aktual, gain, dan kondisi pengujian. Untuk LAeq,60s pilih jendela steady-state 60 detik setelah menyelaraskan onset, bukan seluruh file secara otomatis.
4. Gunakan `capture_plan_120s.csv` sebagai template terpisah untuk pengujian panjang. Untuk pipeline capture otomatis, cadangkan `capture_plan.csv`, salin template 120 s menjadi `capture_plan.csv`, dan sesuaikan jendela waktu/onset serta nama rekaman aktual sebelum menjalankan `RUN_ADVANCED`. Jangan gunakan WAV stimulus sebagai data mikrofon.

Paket v3 tetap dipertahankan (55 WAV) dan ditambah 31 WAV versi 120 detik, sehingga total 86 WAV termasuk 6 fixture sintetis. Lima tone panjang lama tetap tersedia untuk kompatibilitas. `RUN_ME` dan `RUN_ADVANCED` tetap menjalankan pemeriksaan v3; `RUN_120S` adalah entry point khusus generasi MATLAB versi panjang. Tidak ada data hardware aktual di paket ini.
