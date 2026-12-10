# SONOMETRI — Spesifikasi Matematis DSP & Jejak Kode (`DSP_MATEMATIS.md`)

> **Baseline Rujukan**: `ESP32/arduino/SUARA_ESP32S3_V7/acoustic_dsp.h` & `SUARA_ESP32S3_V7.ino`  
> **Implementasi Varian**: `SONOMETRI/firmware/SONOMETRI_V1/sonometri_dsp.h`  
> **Pembanding Independen Host**: `SONOMETRI/tools/dsp_reference_verify.py` & uji C++ native `SONOMETRI/tools/test_dsp_cpp.cpp`  
> **Frekuensi Cuplik Nominal**: $F_s = 48.000\text{ Hz}$ | **Blok Internal**: $N_{\text{blk}} = 6.000$ sampel (`125 ms`) | **Interval Reguler**: $80$ blok = $N_{10\text{s}} = 480.000$ sampel (`10 s`).

---

## 1. Tahap 1 — Unpack I²S 32-Bit → PCM24 Signed → Normalisasi Penuh

- **Source**: `SONOMETRI_V1.ino` (`audioDspTask`, `// FLOW[ACQ-001]`) & `sonometri_dsp.h` (`processI2sBlock`, `// FLOW[DSP-001]`)
- **Audit Packing Baseline V7**:
  - I²S0 dikonfigurasi Philips standard stereo 32-bit (`I2S_DATA_BIT_WIDTH_32BIT`, `I2S_SLOT_MODE_STEREO`, `I2S_STD_SLOT_BOTH`), menangkap pasangan `(L, R)`.
  - Kanal aktif dipilih melalui auto-detect `locked_slot` (`L=0` bila pin `L/R` INMP441 ke `GND`; `R=1` bila ke `3.3 V`).
  - Setiap word 32-bit $r[n] \in \text{int32\_t}$ menyimpan 24-bit *two's complement* rata-kiri (*MSB-aligned*), sehingga unpack signed 24-bit memakai *arithmetic right shift* 8 bit:
    $$s[n] = r[n] \gg 8, \quad s[n] \in [-8.388.608,\; +8.388.607]$$
  - Normalisasi skala penuh digital (*full-scale*):
    $$x[n] = \frac{s[n]}{2^{23}} = \frac{s[n]}{8.388.608}, \quad x[n] \in [-1,0,\; +1,0)$$
- **Deteksi Saturasi / Clipping**:
  - Jika $|s[n]| \ge 8.388.000$ ($\approx -0,0006\text{ dBFS}$), penghitung `clip_count` dinaikkan dan bit `FLAG_CLIPPING` (`0x08`) aktif pada blok 125 ms dan rekaman 10 s terkait.
- **Perbedaan dBFS vs dB SPL**:
  - $\text{dBFS} = 20\log_{10}(x_{\text{rms}})$ (referensi `0 dBFS` = RMS `1,0` pada konvensi gelombang kotak / atau `-3,0103 dBFS` untuk sinus puncak `1,0` sesuai AES17; INMP441 mendefinisikan `-26 dBFS` sebagai RMS keluaran pada `94 dB SPL = 1 Pa RMS`).
  - $\text{dB SPL} = 20\log_{10}(p_{\text{rms}} / p_0)$ dengan tekanan acuan $p_0 = 20\,\mu\text{Pa}$.
- **ID Uji**: `T-DSP-01` (unpack +/-), `T-DSP-02` (clipping), `T-DSP-03` (1 Pa RMS ≈ `93,98 dB SPL`), `T-DSP-04` (setengah amplitudo ≈ `-6,02 dB`).

---

## 2. Tahap 2 — Koreksi DC, HPF 14 Hz, Skala Kalibrasi ($K_{\text{cal}}$), dan Filter Bobot A / Z

- **Source**: `sonometri_dsp.h` (`processI2sBlock`, `// FLOW[DSP-002]`)
- **Tipe Data**: `float` (IEEE-754 FP32 FPU Xtensa LX7 untuk jalur 48 kHz; `double` FP64 untuk akumulator energi $\sum p^2$).

### 2.1 Koreksi DC & HPF Butterworth Orde-4 @ 14 Hz
1. **Estimator DC EMA V7** ($\alpha_{\text{dc}} = 0,0005$, $f_c \approx 3,82\text{ Hz}$, kondisi awal $d[0] = x[0]$ pada sampel pertama):
   $$d[n] = d[n-1] + 0,0005\cdot\big(x[n] - d[n-1]\big)$$
   $$x_0[n] = x[n] - d[n]$$
2. **HPF14 2-SOS Direct Form II Transposed** ($x_h[n] = \text{HPF}_{14}\{x_0[n]\}$):
   $$y[n] = b_0 u[n] + z_1[n-1], \quad z_1[n] = b_1 u[n] - a_1 y[n] + z_2[n-1], \quad z_2[n] = b_2 u[n] - a_2 y[n]$$

| Seksi HPF14 | $b_0$ | $b_1$ | $b_2$ | $a_1$ | $a_2$ |
| :---: | ---: | ---: | ---: | ---: | ---: |
| SOS 0 | `9.983089268e-01` | `-1.996617854e+00` | `9.983089268e-01` | `-1.996616177e+00` | `9.966195300e-01` |
| SOS 1 | `9.992983488e-01` | `-1.998596698e+00` | `9.992983488e-01` | `-1.998595020e+00` | `9.985983757e-01` |

### 2.2 Konversi ke Tekanan Akustik (Pa) & Pembedaan 3 Besaran Kalibrasi
$$p_Z[n] = K_{\text{cal}} \cdot x_h[n] \quad [\text{Pa}]$$
$$K_{\text{cal}} = K_{\text{nom}} \cdot 10^{\Delta_{\text{cal}}/20}, \qquad K_{\text{nom}} = 10^{-S_{\text{nom}}/20}$$

Wajib dibedakan secara eksplisit:
1. **Sensitivitas Nominal ($S_{\text{nom}}$)**: spesifikasi datasheet INMP441, yaitu $-26,0\text{ dBFS}$ pada $1\text{ Pa RMS}$ ($93,9794\text{ dB SPL}$ @ $1\text{ kHz}$), menghasilkan $K_{\text{nom}} = 10^{26/20} = 19,95262315\text{ Pa/FS}$.
2. **Offset Hasil Kalibrasi ($\Delta_{\text{cal}}$ dalam dB)**: koreksi empiris unit fisik hasil perbandingan terhadap kalibrator IEC 60942 (`94,0 dB` / `114,0 dB`) atau SLM acuan terkalibrasi, disimpan persisten di NVS (`0,00 dB` saat mode pabrik/nominal). **Tidak ada klaim autokalibrasi pada suara lingkungan.**
3. **Faktor Skala Efektif ($K_{\text{cal}}$ dalam Pa/FS)**: pengali tunggal akhir yang mengubah amplitudo ternormalisasi $x_h[n]$ ke Pascal.

### 2.3 Jalur Z-Weighting vs Filter Bobot A ($H_A$)
- **Jalur Z (`p_Z[n]`)**: **tidak** melewati filter A atau C, namun tetap melewati koreksi DC dan `HPF14` V7 (respons datar dalam pita `20 Hz – 20 kHz`, atenuasi `< 0,05 dB` di `≥ 30 Hz`, `~ -0,5 dB` di `20 Hz`).
- **Jalur A (`p_A[n] = H_A{p_Z[n]}`)**: 4 seksi SOS biquad FP32 pada $F_s = 48.000\text{ Hz}$ (galat digital maks `0,0064 dB` terhadap kurva analitik IEC 61672-1 pada `20 Hz – 20 kHz`):

| Seksi $H_A$ | $b_0$ | $b_1$ | $b_2$ | $a_1$ | $a_2$ |
| :---: | ---: | ---: | ---: | ---: | ---: |
| SOS 0 | `5.913312743e-01` | `-1.182662549e+00` | `5.913312743e-01` | `-1.893870495e+00` | `8.951597691e-01` |
| SOS 1 | `1.000000000e+00` | `-2.000000000e+00` | `1.000000000e+00` | `-1.994614456e+00` | `9.946217070e-01` |
| SOS 2 | `1.000000000e+00` | `6.520365440e-01` | `6.062256460e-02` | `-3.605833046e-01` | `2.728878163e-02` |
| SOS 3 | `1.000000000e+00` | `1.158018965e-01` | `0.000000000e+00` | `4.258808623e-01` | `0.000000000e+00` |

- **Batas Validitas & Kondisi Awal**: Semua register $z_1, z_2$ diinisialisasi `0,0`. Masa *warm-up* filter (`2,0 s` = 16 blok pertama setelah reset) ditandai `FLAG_WARMUP`.
- **ID Uji**: `T-DSP-05` (DC rejection), `T-DSP-06` (impulse), `T-DSP-07` (A-weight response di `1 kHz`, `2,5 kHz`, `5 kHz`), `T-DSP-08` (floor).

---

## 3. Tahap 3 — Akumulasi Energi Blok `125 ms` → Keluaran Reguler `10 detik`

- **Source**: `sonometri_dsp.h` (`finalizeBlock125ms` `// FLOW[DSP-003]`, `finalizeInterval10s` `// FLOW[DSP-004]`)
- Dengan tekanan acuan $p_0 = 20 \times 10^{-6}\text{ Pa}$ ($p_0^2 = 4 \times 10^{-10}\text{ Pa}^2$):
  1. **Energi per Blok `125 ms`** ($b \in \{0,\dots,79\}$, $N_b = 6.000$ sampel ideal, tipe `double` FP64):
     $$E_{W,b} = \sum_{n=0}^{N_b-1} p_W^2[n] \quad [\text{Pa}^2\cdot\text{sampel}], \qquad W \in \{A, Z\}$$
     $$L_{W,\text{eq},125\text{ms}}(b) = 10\log_{10}\!\left(\frac{E_{W,b}/N_b}{p_0^2}\right)$$
  2. **Perbedaan Wajib `LAeq,125ms` vs `LAF`**:
     - $L_{A,\text{eq},125\text{ms}}$ adalah rata-rata energi linier murni atas 6.000 sampel blok (tanpa memori dari blok sebelumnya).
     - $L_{AF}$ (bila diaktifkan untuk tampilan/trace) memakai detektor eksponensial Fast $\tau_F = 0,125\text{ s}$:
       $$\alpha_F = 1 - e^{-1/(0,125 \cdot F_s)}, \qquad y_F[n] = y_F[n-1] + \alpha_F\big(p_A^2[n] - y_F[n-1]\big), \qquad L_{AF} = 10\log_{10}(y_F/p_0^2)$$
  3. **Penggabungan Energi ke Interval `10 detik`** (menggabungkan **energi & jumlah sampel**, BUKAN rata-rata dB!):
     $$N_{10\text{s}} = \sum_{b=0}^{M-1} N_b, \qquad E_{W,10\text{s}} = \sum_{b=0}^{M-1} E_{W,b}$$
     $$L_{W,\text{eq},10\text{s}} = 10\log_{10}\!\left(\frac{E_{W,10\text{s}} / N_{10\text{s}}}{p_0^2}\right), \qquad W \in \{A, Z\}$$
  4. **Keputusan Interval Tidak Lengkap**:
     - Lengkap normal: $M = 80$ blok dan $N_{10\text{s}} = 480.000$ tanpa gap → `VALID`.
     - Parsial ($0 < N_{10\text{s}} < 480.000$ atau ada gap/warmup) → dihitung hanya dari $N_{10\text{s}}$ sampel aktual (tanpa *zero-fill*!) dan ditandai `PARTIAL` (`FLAG_PARTIAL`).
     - Kosong ($N_{10\text{s}} = 0$) → `INVALID`, nilai dB diisi sentinel `-32768`.
- **ID Uji**: `T-DSP-09` (`5 s 60 dB + 5 s 70 dB = 67,4036 dB`), `T-DSP-10` (interval parsial tanpa zero-fill).

---

## 4. Tahap 4 — Analisis FFT $X[k]$ & Frekuensi Dominan Teragregasi `10 detik`

- **Source**: `sonometri_dsp.h` (`accumulateFftBlock` & `extractDominantHz10s`, `// FLOW[DSP-005]`)
- **Audit Baseline FFT**:
  - Ukuran FFT: $N_{\text{FFT}} = 4.096$ titik @ $F_s = 48.000\text{ Hz}$ → jarak bin tepat:
    $$\Delta f = \frac{48.000}{4.096} = 11,71875\text{ Hz/bin}$$
  - Jendela Hann: $w[i] = 0,5\left(1 - \cos\frac{2\pi i}{N_{\text{FFT}}-1}\right)$, faktor daya koheren $U = \frac{1}{N_{\text{FFT}}}\sum w[i]^2 \approx 0,375$.
  - DFT satu sisi atas $p_Z[n]$ (setelah pengurangan rata-rata blok):
    $$X[k] = \sum_{i=0}^{N_{\text{FFT}}-1} (p_Z[i] - \bar{p}_Z)\,w[i]\,e^{-j2\pi k i / N_{\text{FFT}}}, \qquad k = 0,\dots,2047$$
    $$P_{\text{bin}}[k] = \frac{2\,|X[k]|^2}{U \cdot N_{\text{FFT}}^2} \quad [\text{Pa}^2]$$
- **Agregasi Spektrum 10 Detik (BUKAN Rata-Rata Angka Hz!)**:
  - Selama satu interval 10 detik, setiap frame FFT yang diproses dari blok 125 ms ($K_{\text{frames}} \le 80$) diakumulasikan **energi spektrumnya per bin** (bobot-A per bin $W_A^2[k]$ diterapkan saat perangkingan puncak agar infrasonik 20 Hz tidak membajak nada terdengar):
    $$\bar{P}_{10\text{s}}[k] = \frac{1}{K_{\text{frames}}} \sum_{m=1}^{K_{\text{frames}}} P_{\text{bin}}^{(m)}[k], \qquad S_A[k] = \bar{P}_{10\text{s}}[k]\cdot 10^{A(k\Delta f)/10}$$
  - Pemilihan puncak dilakukan pada $\bar{P}_{10\text{s}}[k]$ untuk $k \in [k_{20\text{Hz}},\,k_{20\text{kHz}}]$ ($k \in [2,\; 1706]$).
- **Kualitas Puncak (*Peak Quality*), Kasus Dua Puncak, & Noise Datar**:
  - Hitung median lokal/global latar $M_{\text{bg}} = \text{median}_{k \in [2..1706]} S_A[k]$ dan rasio tonality:
    $$\text{Prominence}_{\text{dB}} = 10\log_{10}\!\left(\frac{S_A[k^*]}{M_{\text{bg}} + 10^{-24}}\right)$$
  - **Aturan Validitas**:
    - Jika $\text{Prominence}_{\text{dB}} < 6,0\text{ dB}$ **atau** daya pita puncak `< 25 dB SPL` (misal **white noise**, **pink noise**, atau ruangan diam tanpa nada dominan) → keluaran **`UNKNOWN` (`0xFFFF`)**! Tidak pernah mengklaim frekuensi palsu atau `0 Hz`.
    - **Kasus Dua Puncak (Multi-tone)**: Jika ada dua nada kuat (misal `1 kHz` + `2,5 kHz`), dipilih puncak dengan **energi berbobot-A teragregasi 10 detik terbesar** ($k^* = \arg\max S_A[k]$). Jika dua puncak berjarak $< 1,0\text{ dB}$, `dom_hz` tetap melaporkan puncak tertinggi berdasarkan $\arg\max S_A[k]$ dan trace/diagnostik mencatat ambiguitas multi-tone.
    - **Interpolasi & Batas Klaim Resolusi**: Interpolasi log-parabolik 3 titik digunakan untuk mengurangi *scalloping* pada nada tunggal stasioner, namun **resolusi pemisahan dua nada tetap dibatasi grid FFT (`11,71875 Hz/bin`, main-lobe Hann `~4 bin ≈ 47 Hz`)** — tidak diklaim melebihi hasil uji. Nilai disimpan dibulatkan ke `1 Hz` (`uint16`) dan UI menampilkan pembulatan eksplisit.
- **ID Uji**: `T-DSP-11` (`1 kHz`), `T-DSP-12` (`2,5 kHz`), `T-DSP-13` (`5 kHz`), `T-DSP-14` (multi-tone), `T-DSP-15` (seeded white noise → `UNKNOWN`), `T-DSP-16` (seeded pink noise → `UNKNOWN`).

---

## 5. Protokol Uji Konsistensi SLM Acuan (PoC — Bukan Sertifikasi Class 1/2)

> **Peringatan Batas Klaim**: Uji konsistensi ini memverifikasi kinerja PoC SONOMETRI terhadap SLM acuan terkalibrasi; **uji ini BUKAN bukti sertifikasi IEC 61672 Class 1 maupun Class 2.**

1. **Kesepadanan Kondisi**:
   - Bandingkan **`LAeq,10s`** SONOMETRI dengan **`LAeq,10s`** (atau integrasi energi yang sama persis) pada SLM acuan terkalibrasi — **dilarang** membandingkan `LAeq,10s` dengan bacaan `LAF` sesaat!
   - Jarak kapsul INMP441 dan mikrofon SLM acuan $\le 3\text{ cm}$ pada sumbu akustik yang sama (orientasi *grazing* / *free-field* identik), sumber bunyi stasioner (`1 kHz`, `2,5 kHz`, `5 kHz`, dan noise pita lebar) pada minimal 3 tingkat level (`~55`, `75`, `90 dB`).
   - Jika SLM acuan tidak mendukung pembobotan **Z** atau jendela **10 s** yang sepadan, kolom pembandingan `Z` / jendela tersebut **wajib ditandai `BELUM BISA DIBANDINGKAN`**.
2. **Pengulangan & Metrik Laporan**:
   - Minimal **3 pengulangan** per titik uji.
   - Laporkan terpisah: **bias rata-rata ($\bar{e}$)**, **repeatability ($s_r$)**, **galat maksimum ($|e|_{\max}$)**, **noise floor ruangan sunyi**, **drift termal/waktu**, **status clipping**, dan **ketidakpastian SLM acuan** bila tersedia.
3. **Matriks Isolasi Subsistem Wajib**:
   - Jalankan pengujian terpisah untuk 4 konfigurasi: (a) **Audio-only** (kamera OFF, Wi-Fi OFF, SD OFF), (b) **+ Wi-Fi ON**, (c) **+ microSD tulis aktif**, (d) **+ Kamera OV5640 aktif**. Catat kenaikan noise floor atau bias per subsistem.

---

## 6. Fungsi Alih Digital $H(z)$, Evaluasi Kebutuhan DC Blocker + HPF 14 Hz, dan Bukti Stabilitas BIBO Berdasarkan Datasheet

Verifikasi otomatis dijalankan oleh [`tools/stability_transfer_function.py`](tools/stability_transfer_function.py) pada frekuensi cuplik $F_s = 48.000\text{ Hz}$ dengan acuan datasheet **TDK INMP441** (pita datar **60 Hz – 15 kHz**, sensitivitas nominal **$-26\text{ dBFS}$ @ 94 dB SPL**) dan kurva analitik **IEC 61672-1** (pembobotan A dan Z).

### 6.1 Penurunan Rumus Fungsi Alih Digital dari Datasheet (`TDK INMP441` & `IEC 61672-1`)

#### A. Penguatan Statis Mikrofon dari Datasheet `TDK INMP441` ($K_{\text{cal}}$)
Dari datasheet **TDK INMP441** (Rev. 1.1):
- Sensitivitas nominal: $S_{\text{dBFS}} = -26\text{ dBFS}$ pada tekanan akustik $94\text{ dB SPL}$ ($p_{\text{ref}} = 1,0\text{ Pa RMS}$).
- Pita datar respons frekuensi: **$60\text{ Hz} \le f \le 15\text{ kHz}$**; format I²S *24-bit signed two's complement* dalam word 32-bit ($x[n] = s[n]/2^{23}$).

Penurunan faktor konversi skala penuh ke Pascal:
$$x_{\text{RMS}}(1\text{ Pa}) = 10^{S_{\text{dBFS}}/20} = 10^{-26/20} = 0,050118723\;\text{FS}$$
$$K_{\text{nom}} = \frac{1,0\text{ Pa}}{x_{\text{RMS}}(1\text{ Pa})} = 10^{+26/20} = 19,95262315\;\text{Pa/FS}, \qquad K_{\text{cal}} = K_{\text{nom}}\cdot 10^{\Delta_{\text{cal}}/20}$$

#### B. Penurunan Fungsi Alih DC Blocker EMA ($H_{\text{DC}}(z)$)
Mikrofon MEMS digital membawa *DC offset* statis ($-3\%\text{ sampai }-8\%\text{ FS}$). Firmware menerapkan *exponential moving average* (EMA) dengan $\alpha = 0,0005$ dan $R = 1 - \alpha = 0,9995$ pada `sonometri_dsp.h`:
$$d[n] = R\,d[n-1] + (1 - R)\,x[n], \qquad y_{\text{DC}}[n] = x[n] - d[n]$$
Ambil transformasi-$Z$ (kondisi awal nol):
$$D(z) = \frac{1 - R}{1 - R\,z^{-1}}\,X(z) \implies H_{\text{DC}}(z) = \frac{Y_{\text{DC}}(z)}{X(z)} = 1 - \frac{1 - R}{1 - R\,z^{-1}} = \frac{R\,(1 - z^{-1})}{1 - R\,z^{-1}} = \frac{0,9995\,(1 - z^{-1})}{1 - 0,9995\,z^{-1}}$$
- **Zero** tepat di $z = 1$ ($\omega = 0 \Rightarrow |H_{\text{DC}}(e^{j0})| = 0$, memblokir DC murni secara eksak).
- **Pole tunggal** di $p_1 = 0,9995 < 1$, frekuensi potong $-3\text{ dB}$:
  $$f_{-3\text{dB}} \approx \frac{F_s\,(1 - R)}{2\pi} = \frac{48.000 \times 0,0005}{2\pi} \approx 3,82\text{ Hz}$$

#### C. Penurunan Fungsi Alih HPF 14 Hz Butterworth Orde-4 ($H_{\text{HP14}}(z)$)
Untuk meredam infrasonik/angin di bawah pita dengar sekaligus mempertahankan respons datar di atas $20\text{ Hz}$, dipakai prototipe analog *high-pass* Butterworth orde-4 ($f_c = 14\text{ Hz}$, $F_s = 48.000\text{ Hz}$):
1. ***Pre-warping* frekuensi sudut** untuk transformasi bilinear:
   $$\Omega_c = 2 F_s \tan\!\left(\frac{\pi f_c}{F_s}\right) = 96.000 \tan\!\left(\frac{14\pi}{48.000}\right) \approx 87,9646\text{ rad/s}$$
2. **Prototipe analog $s$-domain** (faktor kualitas Butterworth orde-4: $Q_1 = \frac{1}{2\cos(3\pi/8)} \approx 0,5412$ dan $Q_2 = \frac{1}{2\cos(\pi/8)} \approx 1,3066$):
   $$H_{\text{HP14}}(s) = \frac{s^2}{s^2 + \frac{\Omega_c}{Q_1}s + \Omega_c^2}\cdot\frac{s^2}{s^2 + \frac{\Omega_c}{Q_2}s + \Omega_c^2}$$
3. **Transformasi bilinear** $s = 2 F_s \frac{1 - z^{-1}}{1 + z^{-1}}$ menghasilkan tepat 2 seksi SOS di `sonometri_dsp.h`:
   $$H_{\text{HP14}}(z) = \frac{0,9983089 - 1,9966179\,z^{-1} + 0,9983089\,z^{-2}}{1 - 1,9966162\,z^{-1} + 0,9966195\,z^{-2}}\cdot\frac{0,9992983 - 1,9985967\,z^{-1} + 0,9992983\,z^{-2}}{1 - 1,9985950\,z^{-1} + 0,9985984\,z^{-2}}$$
   Menghasilkan 4 zero di $z = 1$ dan 2 pasang pole konjugat kompleks: $p_{1,2} = 0,9983081 \pm j0,0007003$ ($|p| = 0,9983083 < 1$) dan $p_{3,4} = 0,9992975 \pm j0,0016918$ ($|p| = 0,9992989 < 1$).

#### D. Penurunan Fungsi Alih Filter Pembobotan A Standar `IEC 61672-1` ($H_A(z)$)
Dari standar **IEC 61672-1:2013 (§5.4.6 & Annex E)**, respons pembobotan-A kontinu didefinisikan oleh 4 frekuensi pole standar:
$$f_1 = 20,598997\text{ Hz},\quad f_2 = 107,65265\text{ Hz},\quad f_3 = 737,86223\text{ Hz},\quad f_4 = 12.194,217\text{ Hz}$$
dengan $\omega_i = 2\pi f_i$ dan faktor normalisasi $0\text{ dB}$ pada $1\text{ kHz}$ ($K_A = 10^{+2,0/20} \approx 1,2589254$):
$$H_A(s) = \frac{K_A\,\omega_4^2\,s^4}{(s + \omega_1)^2\,(s + \omega_2)\,(s + \omega_3)\,(s + \omega_4)^2}$$
Diskretisasi pada $F_s = 48.000\text{ Hz}$ melalui transformasi bilinear $s = 2 F_s \frac{1 - z^{-1}}{1 + z^{-1}}$ yang difaktorkan menjadi 4 seksi SOS biquad (dengan seksi ke-4 sebagai kompensasi *frequency warping* mendekati Nyquist) menghasilkan tepat koefisien di `sonometri_dsp.h`:
- **SOS 1** (pole $f_2, f_3$): $\displaystyle H_{A,1}(z) = \frac{0,5913313 - 1,1826625\,z^{-1} + 0,5913313\,z^{-2}}{1 - 1,8938705\,z^{-1} + 0,8951598\,z^{-2}}$ → pole riil $p = 0,9860069$ dan $0,9078636$.
- **SOS 2** (pole ganda $f_1$): $\displaystyle H_{A,2}(z) = \frac{1 - 2\,z^{-1} + z^{-2}}{1 - 1,9946145\,z^{-1} + 0,9946217\,z^{-2}}$ → pole riil $p = 0,9973118$ dan $0,9973026$.
- **SOS 3** (pole ganda $f_4$): $\displaystyle H_{A,3}(z) = \frac{1 + 0,6520365\,z^{-1} + 0,0606226\,z^{-2}}{1 - 0,3605833\,z^{-1} + 0,0272888\,z^{-2}}$ → pole riil $p = 0,2525156$ dan $0,1080677$.
- **SOS 4** (kompensasi *warping*): $\displaystyle H_{A,4}(z) = \frac{1 + 0,1158019\,z^{-1}}{1 + 0,4258809\,z^{-1}}$ → pole riil $p = -0,4258809$.

#### E. Fungsi Alih Kaskade End-to-End (Jalur Z dan Jalur A)
$$H_{\text{total},Z}(z) = K_{\text{cal}}\cdot H_{\text{DC}}(z)\cdot H_{\text{HP14}}(z), \qquad H_{\text{total},A}(z) = K_{\text{cal}}\cdot H_{\text{DC}}(z)\cdot H_{\text{HP14}}(z)\cdot \prod_{k=1}^{4} H_{A,k}(z)$$
Karena transformasi bilinear memetakan seluruh bidang kiri $s$-plane ($\text{Re}(s) < 0$) secara bijektif ke dalam lingkaran satuan $z$-plane ($|z| < 1$), setiap seksi stabil secara teoretis dan diverifikasi ulang secara numerik setelah kuantisasi `float32` FPU ESP32-S3 pada Tabel §6.2.

### 6.2 Ringkasan Verifikasi Stabilitas BIBO (`float64` & Kuantisasi `float32` ESP32-S3)

Syarat perlu dan cukup stabilitas BIBO sistem LTI kausal diskrit adalah **seluruh pole terletak ketat di dalam lingkaran satuan** ($|p_i| < 1$). Pengujian dilakukan pada koefisien presisi ganda (`float64`) dan setelah kuantisasi `float32` seperti yang dieksekusi FPU ESP32-S3:

| Tahap / Kaskade | Seksi SOS | Jumlah Pole | $\max |p|$ (`float64`) | $\max |p|$ (`float32`) | Margin $1-\max|p|$ (`float32`) | Puncak Ekor Impuls @ 100 ms (`float32`) | Status BIBO |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `DC_BLOCKER_EMA` | 1 | 2 | `0.9995000` | `0.9995000` | `0.0005000` | `7.75e-24` | **STABIL** |
| `HPF14_BUTTERWORTH_4TH` | 2 | 4 | `0.9992989` | `0.9992990` | `0.0007010` | `2.90e-31` | **STABIL** |
| `IEC61672_A_WEIGHT_4SOS` | 4 | 8 | `0.9973118` | `0.9975042` | `0.0024958` | `1.31e-42` | **STABIL** |
| `CASCADE_Z_PATH_DC_HPF14` | 3 | 6 | `0.9995000` | `0.9995000` | `0.0005000` | `4.39e-26` | **STABIL** |
| `CASCADE_A_PATH_DC_HPF14_AW` | 7 | 14 | `0.9995000` | `0.9995000` | `0.0005000` | `1.40e-28` | **STABIL** |

### 6.3 Jawaban Rekayasa: Mengapa DC Blocker + HPF 14 Hz Wajib Dipertahankan

1. **Filter Pembobotan A di SONOMETRI adalah IIR 4-SOS (bukan FIR), dan TIDAK dilalui jalur `LZeq` maupun FFT**: Meskipun $H_A(z)$ meredam DC pada jalur A, keluaran **`LZeq` (bobot Z, datar 20 Hz – 20 kHz)** dan **FFT 4.096 titik** diambil **sebelum** filter A.
2. **Karakteristik DC Offset Mikrofon MEMS `INMP441`**: Mikrofon MEMS digital membawa *DC offset* statis sebesar $\sim 3\%\text{–}8\%$ *full-scale* (setara $\sim 85\text{–}105\text{ dB SPL}$ palsu). Tanpa DC Blocker + HPF 14 Hz, pembacaan **`LZeq` akan terkunci di ~85–105 dBZ palsu meski ruangan sunyi**, dan bin frekuensi rendah FFT mengalami *spectral leakage*.
3. **Dampak Sangat Kecil di Pita Datasheet `INMP441` (`60 Hz – 15 kHz`)**:
   - Redaman dekat DC (`0,001 Hz`) pada jalur Z mencapai **`-228,59 dB`**.
   - Deviasi maksimum jalur Z pada pita datar `60 Hz – 15 kHz` hanya **`0,01969 dB`** (`-0,0197 dB` @ 60 Hz; `-0,0022 dB` @ 1 kHz – 15 kHz).
   - Galat maksimum kaskade penuh jalur A (`DC + HPF14 + IEC A`) terhadap kurva analitik IEC 61672-1 pada pita `60 Hz – 15 kHz` hanya **`0,02403 dB`** (`-0,0026 dB` @ 1 kHz; `-0,0021 dB` @ 2,5 kHz; `-0,0034 dB` @ 5 kHz) — jauh lebih kecil daripada toleransi IEC 61672-1 Class 1 sekalipun ($\pm 1,0\text{ dB}$ @ 1 kHz, $\pm 1,5\text{ dB}$ @ 63 Hz).

### 6.4 Artefak Bukti Stabilitas & Respons Frekuensi

- Skrip uji: [`tools/stability_transfer_function.py`](tools/stability_transfer_function.py)
- Laporan JSON lengkap: [`evidence/filter_stability_report.json`](evidence/filter_stability_report.json)
- Tabel koordinat seluruh pole (`float64` & `float32`): [`evidence/filter_stability_poles.csv`](evidence/filter_stability_poles.csv)
- Grafik Peta Pole-Zero & Bode Respons Frekuensi vs Pita Datasheet INMP441: [`evidence/filter_stability_bode_pz.png`](evidence/filter_stability_bode_pz.png)
