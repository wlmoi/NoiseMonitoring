# SONOMETRI — Matriks Standar, Ruang Lingkup & Batas Klaim (`STANDARDS_MATRIX.md`)

Dokumen ini memetakan standar IEC yang relevan terhadap rancangan, pengujian PoC, dan batas klaim SONOMETRI secara ketat.

> [!CAUTION]
> **Aturan Kejujuran Standar (Wajib Dipatuhi di Seluruh Laporan & Presentasi TA):**
> 1. **TIDAK ADA** klaim bahwa SONOMETRI telah "memenuhi / tersertifikasi / lulus" IEC 61672 Class 1/2, IEC 60529 IP54, IEC 61010-1, atau IEC 61326-1.
> 2. Nomor klausul atau angka toleransi spesifik yang tidak diverifikasi langsung dari naskah standar resmi **TIDAK DIKARANG**.
> 3. Pengujian host (vektor sintetis) hanya memverifikasi **implementasi digital (DSP & codec)**, **bukan** respons elektroakustik mikrofon `INMP441`, casing, atau sertifikasi SLM.
> 4. Pengujian konsistensi lapangan terhadap SLM acuan terkalibrasi menghasilkan bukti **repeatability & galat tingkat PoC**, **bukan** evaluasi tipe (*type evaluation*) Class 1/2.

---

## 1. Matriks Standar IEC yang Relevan

| Standar | Edisi Acuan (Cek Publikasi Resmi IEC) | Ruang Lingkup Aplikasi pada SONOMETRI | Metode Evaluasi yang Berlaku | Batas Klaim Saat Ini | Bukti yang Ada / Diperlukan |
|---|---|---|---|---|---|
| **IEC 61672-1** | Ed. 2.0 (2013) — [IEC Webstore 5708](https://webstore.iec.ch/en/publication/5708) | Spesifikasi elektroakustik Sound Level Meter (pembobotan frekuensi A/Z, integrasi energi $L_{W,\text{eq},T}$, detektor waktu Fast $\tau=125\text{ ms}$) | Verifikasi kurva digital 4-SOS A-weighting & akumulasi energi pada host; perbandingan lapangan terhadap SLM acuan terkalibrasi pada jendela setara (`LAeq,10s`) | **Hanya jalur DSP digital terverifikasi** (`max err 0.0043 dB` @ 20 Hz–20 kHz, host). **BUKAN** bukti kepatuhan Class 1/2 | **Ada (Host):** [`dsp_host_test_results.csv`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/dsp_host_test_results.csv), [`cpp_host_unit_tests.txt`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/evidence/cpp_host_unit_tests.txt). **Belum ada:** Uji akustik SLM acuan (`BELUM DIUJI`) |
| **IEC 61672-2** | Ed. 2.0 (2013) / AMD1 (2017) — [IEC Webstore 60360](https://webstore.iec.ch/en/publication/60360) | Prosedur evaluasi pola / tipe (*pattern evaluation tests*) untuk sertifikasi SLM resmi di laboratorium terakreditasi | Tidak dijalankan pada skala TA/PoC (memerlukan ruang anechoic, uji lingkungan/EMC terkontrol penuh) | **Di luar ruang lingkup PoC** — tidak boleh diklaim lulus evaluasi tipe | Referensi metodologi pengujian saja |
| **IEC 61672-3** | Ed. 2.0 (2013) — [IEC Webstore 5710](https://webstore.iec.ch/en/publication/5710) | Prosedur uji berkala (*periodic testing*) SLM menggunakan kalibrator akustik & sinyal listrik | Adaptasi prosedur verifikasi berkala tingkat PoC (cek `1 kHz`, linieritas, noise floor, repeatability ≥ 3 ulangan) | **BELUM DIUJI** (menunggu kalibrator akustik & SLM acuan) | Protokol uji terdokumentasi di [`DSP_MATEMATIS.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/DSP_MATEMATIS.md) §6 |
| **IEC 60942** | Ed. 3.0 (2017) — [IEC Webstore 30045](https://webstore.iec.ch/en/publication/30045) | Kalibrator suara (*sound calibrators*, mis. 94 dB / 114 dB @ 1 kHz Class 1/2) sebagai acuan kalibrasi `cal_offset_db` | Menetapkan `cal_offset_db` fisik pada profil `USER_1KHZ_94DB` di NVS (bukan autokalibrasi dari kebisingan lingkungan!) | **BELUM DIUJI** (kalibrator akustik fisik belum tersedia pada sesi ini) | Parameter `cal_profile_id` & `cal_offset_cdb` siap di firmware (`sonometri_types.h`) |
| **IEC 60529** | Ed. 2.2 (2013) — [IEC Webstore 2452](https://webstore.iec.ch/en/publication/2452) | Derajat proteksi selungkup (*Ingress Protection*, **Target: IP54** — proteksi debu terbatas & cipratan air dari segala arah) | Evaluasi rakitan lengkap (box + gasket + jendela kamera + vent ePTFE + gland + head mic); uji kebocoran awal HANYA dengan tisu kering tanpa elektronik | **TARGET DESAIN (`BELUM DIUJI`)**. Label IP65 box/gland kosong **BUKAN** bukti IP54 rakitan | Rancangan & titik risiko di [`CAD_MECHANICAL.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/CAD_MECHANICAL.md) & Diagram 07 |
| **IEC 61010-1** | Ed. 3.1 (2017) — [IEC Webstore 59769](https://webstore.iec.ch/en/publication/59769) | Persyaratan keselamatan listrik peralatan ukur, kontrol & laboratorium | Berlaku terbatas pada catu daya rendah (`5 V` USB / powerbank SELV terisolasi) dan proteksi tegangan salah (larangan 5 V ke GPIO/INMP441, cek kontinuitas baseboard daya mati) | **Pedoman keselamatan catu rendah** — tidak diklaim tersertifikasi penuh | Daftar periksa daya mati di [`HARDWARE_AND_MIC_MODES.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/HARDWARE_AND_MIC_MODES.md) §4 |
| **IEC 61326-1** | Ed. 3.0 (2020) — [IEC Webstore 62793](https://webstore.iec.ch/en/publication/62793) | Persyaratan kompatibilitas elektromagnetik (EMC) untuk peralatan ukur | Mitigasi desain: tautan diferensial LVDS 100 Ω untuk `MIC-1M/10M`, shield grounding satu ujung, pemisahan kompartemen baterai vs PCB/antena, koeksistensi Wi-Fi + kamera + SD | **Mitigasi desain saja (`BELUM DIUJI` EMC lab)** | Rancangan LVDS & koeksistensi di [`HARDWARE_AND_MIC_MODES.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/HARDWARE_AND_MIC_MODES.md) §2–§3 |
| **IEC 61260-1** | (Tidak dijadikan klaim pada SONOMETRI V1) | Filter pita 1/1 dan 1/3 oktaf | **DIKELUARKAN dari logging reguler SONOMETRI V1** sesuai kontrak produk (array 1/3 oktaf tidak dicatat ke storage). Hanya membawa implikasi bila di masa depan suatu fitur pita oktaf benar-benar dinilai | **TIDAK DITERAPKAN / TIDAK DIKLAIM** pada SONOMETRI V1 | Kontrak data [`DATA_FORMAT.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/DATA_FORMAT.md) |

---

## 2. Catatan Gap Dokumen TA (B200: 60 Detik vs SONOMETRI: 10 Detik)

Audit [`BASELINE_MAP.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/BASELINE_MAP.md) dan [`ASSUMPTIONS.md`](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/ASSUMPTIONS.md) mencatat:
- Baseline V7 menyimpan ringkasan **60 detik**, sedangkan varian produk SONOMETRI V1 diwajibkan menyimpan rekaman reguler **10 detik** (`480.000` sampel @ `48 kHz`) dan **tidak** menulis ringkasan 60 detik di varian.
- **Status Gap B200**: Jika dokumen spesifikasi TA (B200) masih mewajibkan tabel/interval 60 detik, hal ini dicatat eksplisit sebagai **GAP KEPUTUSAN TA** (bukan kepatuhan otomatis). Secara matematis, setiap 6 rekaman 10 detik dari SONOMETRI dapat diagregasi secara eksak di pasca-proses ekspor menjadi $L_{W,\text{eq},60\text{s}}$ melalui penjumlahan energi tertimbang jumlah sampel tanpa kehilangan ketelitian, namun keputusan apakah spesifikasi B200 direvisi ke 10 detik harus ditetapkan oleh tim/dosen TA.

---

## 3. Pemisahan Pembuktian PoC vs Standar Formal

| Lapisan Bukti | Apa yang Sudah Terbukti | Apa yang Masih `BELUM DIUJI` |
|---|---|---|
| **1. Audit Source & Pinout** | Zero konflik GPIO (`static_assert` di kedua profil `SDMMC=0` & `SDMMC=1`), zero auto-format, 25/25 Flow ID verbatim cocok | Kontinuitas fisik slot microSD `ESP-0100` (`38/39/40`), bebasnya `GPIO42`, dan 38-pin baseboard |
| **2. Kompilasi Firmware** | Baseline V7 + SONOMETRI V1 (`no_sd` & `with_sd`) terkompilasi di direktori terpisah | Flash & boot fisik di board (tertunda izin flash) |
| **3. Uji Host (Sintetis & Replay)** | 15/15 unit test C++17 + 15/15 verifikasi Python/SciPy + replay 536.880 rekaman (62 hari + wrap + restart + 800 fault SD) | — |
| **4. Uji Board Fisik (10 Menit)** | Protokol siap (`4.800` blok / `60` rekaman / `28.800.000` sampel) | Eksekusi board tanpa/dengan kamera+Wi-Fi+SD; mode `MIC-0M/1M/10M` |
| **5. Uji Akustik SLM & Lingkungan** | Protokol ≥ 3 ulangan/titik & uji tisu kering IP54 siap | Perbandingan SLM acuan terkalibrasi, kalibrator IEC 60942, soak 62 hari fisik, uji IP54 & akustik vent |
