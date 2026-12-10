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
