# Modul Praktikum Sonometri Testing

## 1. Tujuan
Folder ESP32 testing berisi sketch pengukuran uji terpisah, web lokal, ekspor CSV per detik dan ringkasan, skrip build, serta lembar kerja. Tidak mengubah aplikasi Sonometri utama.

Uji apakah prototipe ESP32-S3 dan INMP441 merekam 60 detik tanpa kehilangan data yang terdeteksi, mengikuti perubahan level SLM acuan, dan merespons nada pada rentang yang diuji. Praktikum ini adalah pembandingan prototipe, bukan evaluasi tipe atau sertifikasi kelas alat [1], [2].

## 2. Alat dan persiapan
- ESP32-S3 N16R8 dengan INMP441, kabel USB data, laptop, generator sinus, amplifier jika diperlukan, speaker, dua tripod, dan meteran. Gunakan SLM acuan dengan sertifikat kalibrasi berlaku serta cakupan frekuensi yang sesuai. Siapkan kalibrator akustik dan adaptor yang cocok, serta alat spektrum acuan bila ada [3], [4].
- Pasang kedua kapsul sedekat mungkin tanpa saling menghalangi, setinggi sama, dan sekitar 1 m dari sumber. Ikuti orientasi yang ditentukan produsen. Catat jarak dari speaker ke masing-masing kapsul. Hindari sudut ruangan dan permukaan reflektif bila memungkinkan. Satu meter adalah rancangan praktikum, bukan jarak yang diwajibkan IEC.
- Cek SLM acuan dengan kalibrator sebelum dan sesudah sesi. Untuk INMP441, gunakan adaptor tervalidasi jika hendak menetapkan offset. Tanpa adaptor yang cocok, jangan mengubah offset dengan speaker atau suara ruangan. Catat konfigurasi, status kalibrasi, dan penyimpangan cek awal dan akhir [4].
- Buka `Sonometri_Testing/Sonometri_Testing.ino` di Arduino IDE. Pilih ESP32S3 Dev Module, USB CDC On Boot Enabled, USB Mode Hardware CDC, 16 MB QIO, OPI PSRAM, dan skema partisi V7 yang sama `app3M_fat9M_16MB`. Pilih port dan unggah tanpa Erase All Flash. `build.ps1` hanya mengompilasi. Upload mengganti aplikasi aktif, bukan file sumber V7. Untuk kembali, unggah sketch V7 lagi. Firmware testing tidak menulis profil kalibrasi atau mengakses histori LittleFS.
- Hubungkan laptop ke Wi-Fi `Sonometri-Testing` dengan sandi `sonometri60`. Buka http://192.168.4.1. Pilih slot sesuai pin L/R. Pin I2S sama dengan Arduino V7: BCLK 40, WS 41, SD 1. Pertahankan offset dan konfigurasi sepanjang seri uji.

## 3. Langkah yang diulang tiap sesi
1. Isi ID uji unik, bentuk gelombang, frekuensi generator, jarak, dan target level. Atur level berdasarkan pembacaan **SLM acuan**, bukan skala volume atau tegangan generator.
2. Biarkan nada stabil. Tekan **Mulai Uji 60 Detik**. Firmware membuang sekitar satu detik awal untuk pemantapan filter. Mulai integrasi SLM acuan sedekat mungkin dengan awal pengukuran, pakai interval dan pembobotan yang sama, lalu catat jam mulai dan berakhir kedua alat. Kotak konfirmasi tidak boleh dicentang bila jendela atau metode belum cocok.
3. Cek ringkasan dan simpan **CSV Per Detik** dan **Ringkasan Uji** sebelum memulai sesi berikutnya atau mematikan perangkat. Sesi terbaru saja tersimpan di RAM. Waktu UTC ringkasan berasal dari perintah browser, bukan waktu perangkat. Simpan spektrum terpisah dari alat acuan apabila tersedia.

## 4. Lima skenario fisik
1. **LAT · Latar.** Speaker mati. Ukur 60 detik. Catat LAeq dan LZeq kedua alat serta kondisi ruangan. Ini latar ruangan yang terukur, bukan noise internal kapsul.
2. **REF · Titik kontrol.** Sinus 1 kHz, jarak 1 m, target sekitar 70 dBZ. Pastikan 60 baris lengkap, tanpa clipping, overrun, galat I2S atau jendela buruk. Cek perubahan level saat sumber menyala. Ini pemeriksaan awal agar salah sambung atau salah slot ketahuan.
3. **LEV · Linearitas.** Sinus 1 kHz, 1 m, target 55, 70, dan 85 dBZ jika kondisi aman dan sumber stabil. Ulangi tiap level tiga kali. Bandingkan perubahan pembacaan dengan perubahan level yang benar-benar dibaca acuan. Jika level terendah bercampur dengan latar, tandai belum teruji. Jangan memaksa level tinggi.
4. **FRE · Respons frekuensi 20 Hz sampai 20 kHz.** Gunakan nada sinus terpisah, bukan sweep kontinu untuk mengambil Leq 60 detik. Uji kontrol 1 kHz di awal dan akhir. Mulai dari pita utama proyek, lalu perluas ke tepi rendah dan tinggi. Gunakan [Matriks Uji Frekuensi](Matriks_Uji_Frekuensi.csv) dengan 31 titik nominal. Ini daftar stimulus praktikum, bukan pengujian filter sepertiga oktaf menurut IEC [5].
5. **JAR · Jarak.** Tetapkan sinus 1 kHz sekitar 70 dBZ pada 1 m. Pertahankan volume generator. Ukur pada 0,5 m, 1 m, dan 2 m. Pindahkan kedua alat bersama-sama. Bandingkan apakah perubahan Sonometri mengikuti acuan. Jangan pakai 6 dB sebagai syarat lulus di ruangan biasa.

### Cara menjalankan uji frekuensi
1. **Atur sumber.** Putar sinus dari laptop lewat speaker eksternal. Kalau tersedia, gunakan koneksi kabel dan matikan EQ, bass boost, normalisasi, serta efek audio. Letakkan kedua mikrofon sekitar 1 m dari speaker. Jaga posisi dan orientasi tetap. Angka volume laptop adalah pengaturan sumber, bukan tekanan suara. Catat persentase volume untuk pengulangan.
2. **Saring 31 titik.** Mulai dengan level rendah, kemudian atur tiap frekuensi agar SLM acuan membaca sekitar 70 dBZ jika mampu. Amati 10 sampai 15 detik per nada. Periksa bahwa fundamental benar-benar muncul pada FFT acuan atau mikrofon ukur yang sesuai. Jika tidak ada FFT, satu pita sepertiga oktaf yang tepat bisa menyaring kandidat, tetapi tidak membuktikan frekuensi tepat atau menjamin tidak ada distorsi. Catat latar pada pita yang sama. Selisih minimal 10 dB terhadap latar dipakai sebagai saringan internal praktikum, bukan batas resmi IEC. Jangan menambah volume hanya karena nada rendah atau tinggi tidak terdengar.
3. **Rekam titik valid selama 60 detik.** Secara prioritas, ukur 63, 125, 250, 500, 1.000, 2.000, 4.000, dan 8.000 Hz. Ulangi titik batas, titik dengan penyimpangan, dan titik 1 kHz tiga kali bila waktunya cukup. Lanjutkan ke semua titik yang sumber dan acuannya sanggup ukur. Pada treble tukar posisi mikrofon dan ulangi bila selisih berubah. Bandingkan LZeq dengan LZeq dan LAeq dengan LAeq dari interval yang sama [1], [6], [7].
4. **Beri status per titik.** Gunakan valid untuk pembandingan, sumber lemah atau terdistorsi, acuan di luar spesifikasi, atau data Sonometri tidak valid. Jangan isi angka nol untuk titik tidak teruji. Simpulkan hanya titik yang terverifikasi. Jika sebagian berhasil, jangan tulis “akurat 20 Hz sampai 20 kHz”. Datasheet INMP441 memberi titik rendah turun 3 dB pada 60 Hz dan batas respons atas yang dicantumkan 15 kHz. Dua ujung rentang tetap boleh diuji sebagai eksplorasi [3].
5. **Pisahkan tes DSP.** Jika uji akustik tertahan oleh speaker atau acuan, gunakan sinus sintetis pada 48 kHz untuk menguji filter digital secara terpisah. Bandingkan selisih A terhadap Z dan C terhadap Z dengan respons yang ditetapkan, dengan memperhitungkan respons jalur Z sendiri. Ini mengecek firmware, bukan membuktikan respons mikrofon [1].

### SLM acuan dan kalibrator
- Sebelum uji, foto label dan minta nomor model, kelas, kapsul, cakupan pembobotan Z, kemampuan LAeq dan LZeq, FFT atau pita sepertiga oktaf, serta sertifikat kalibrasi. Jangan anggap tulisan Kelas 1 otomatis membuktikan konfigurasi itu cocok di 20 kHz. Contoh kandidat pinjaman: B&K 2250 atau 2270 dengan opsi FFT BZ-7230 dan kapsul 4190. Periksa opsi, kapsul, konfigurasi, sertifikat, dan ketersediaannya langsung. HBK 2255 dapat dipakai bila rentang dan opsi sesuai. Manual 2255 menyatakan pusat pita 16 Hz sampai 16 kHz untuk mode analisis pita yang disebutkan, bukan bukti FFT 20 kHz [8], [9].
- Kalibrator seperti B&K 4231 menghasilkan 94 dB SPL pada 1 kHz ketika dipasang dengan kopling yang tepat. Gunakan untuk cek sensitivitas SLM sebelum dan sesudah sesi. Itu berbeda dari laptop dan speaker yang membangkitkan banyak frekuensi. Jika laboratorium belum memiliki adaptor INMP441 yang tervalidasi, cukup cek SLM acuan dan pertahankan offset Sonometri. Jangan menyebut speaker sebagai kalibrator [4], [10].

## 5. Pengolahan dan keputusan
- Untuk tiap pembobotan, galat bertanda = Leq Sonometri dikurangi Leq acuan pada interval yang sama. Leq adalah rata-rata energi. Jangan merata-ratakan angka dB aritmetika. Pisahkan Hz generator, frekuensi fundamental hasil acuan, dan level dalam dB. Keluaran nada target dan harmonik kedua di CSV adalah dBFS puncak digital, bukan Hz hasil pengukuran atau dB SPL.
- U95 berasal dari evaluasi ketidakpastian yang didokumentasikan. Pertimbangkan pengulangan, sertifikat acuan, penempatan kapsul, kestabilan sumber, latar dan penyelarasan waktu [6]. Jangan isi 0 atau menganggap tiga ulangan sudah cukup untuk menentukan U95.
- Di panel **Bandingkan titik uji**, masukkan hasil acuan, U95, batas bawah dan atas galat, batas maksimum U95, serta sumber batas sesuai metode dan kelas. Firmware membandingkan galat dan U95 terhadap batas berbeda. Jika syarat belum tersedia, hasilnya belum dapat dinilai. Jangan menempelkan toleransi respons frekuensi IEC ke sembarang metode pembandingan.
- Jika dianalisis sebagai target proyek B200, laporkan terpisah kriteria untuk LAeq 60 detik: nilai mutlak galat ditambah U95 tidak melebihi 3 dBA. Itu bukan definisi resmi Kelas 2.
- Kelas 1 dan Kelas 2 berlaku pada alat lengkap. IEC 61672 tidak memiliki Kelas 3. Untuk klaim formal diperlukan evaluasi tipe IEC 61672-2. Uji berkala menurut IEC 61672-3 adalah pemeriksaan terbatas, bukan penggantinya [1], [2], [11].
- Kumpulkan dua CSV per ID, ringkasan galat per frekuensi dan level, catatan kalibrasi awal dan akhir, serta daftar titik lolos, gagal, atau belum dapat dinilai. Tandai rekaman tidak valid jika ada overrun, clipping, atau interval tidak lengkap. Ulangi data yang bermasalah [12].

## 6. Referensi IEEE

[1] International Electrotechnical Commission, *Electroacoustics: Sound level meters, Part 1: Specifications*, IEC 61672-1:2013, 2013. [Online]. Available: https://webstore.iec.ch/en/publication/5708

[2] International Electrotechnical Commission, *Electroacoustics: Sound level meters, Part 2: Pattern evaluation tests*, IEC 61672-2:2013+AMD1:2017, 2017. [Online]. Available: https://webstore.iec.ch/en/publication/60360

[3] TDK InvenSense, *INMP441: Omnidirectional Microphone with Bottom Port and I²S Digital Output*, datasheet DS-INMP441-00. [Online]. Available: https://product.tdk.com/system/files/dam/doc/product/sw_piezo/mic/mems-mic/data_sheet/inmp441.pdf

[4] International Electrotechnical Commission, *Electroacoustics: Sound calibrators*, IEC 60942:2017, 2017. [Online]. Available: https://webstore.iec.ch/en/publication/30045

[5] International Electrotechnical Commission, *Electroacoustics: Octave-band and fractional-octave-band filters, Part 1: Specifications*, IEC 61260-1:2014, 2014. [Online]. Available: https://webstore.iec.ch/en/publication/5063

[6] Joint Committee for Guides in Metrology, *Evaluation of measurement data: Guide to the expression of uncertainty in measurement*, JCGM 100:2008, 2008. [Online]. Available: https://www.bipm.org/en/doi/10.59161/jcgm100-2008e

[7] International Electrotechnical Commission, *Electroacoustics: Methods to determine corrections to obtain the free-field response of a sound level meter*, IEC 62585:2012, 2012. [Online]. Available: https://webstore.iec.ch/en/publication/7225

[8] Brüel & Kjær, *User Manual: FFT Analysis Software BZ-7230 and Tone Assessment Option BZ-7231, for use with Types 2250 and 2270*, BE1778, ch. 8. [Online]. Available: https://www.bksv.com/downloads/2250/be1778.pdf#page=102

[9] Hottinger Brüel & Kjær, *Sound Level Meter Type 2255: Instruction Manual*, BE1917. [Online]. Available: https://www.bksv.com/downloads/2255/instruction%20manual/be1917.pdf#page=72

[10] Brüel & Kjær, *Sound Calibrator Type 4231: Product Data*, BP1311. [Online]. Available: https://www.bksv.com/media/doc/bp1311.pdf

[11] International Electrotechnical Commission, *Electroacoustics: Sound level meters, Part 3: Periodic tests*, IEC 61672-3:2013, 2013. [Online]. Available: https://webstore.iec.ch/en/publication/5710

[12] Espressif Systems, “Inter-IC Sound (I2S),” *ESP-IDF Programming Guide for ESP32-S3*, v5.5. [Online]. Available: https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-reference/peripherals/i2s.html

[13] International Organization for Standardization, *Acoustics: Description, measurement and assessment of environmental noise, Part 2: Determination of sound pressure levels*, ISO 1996-2:2017, 2017. [Online]. Available: https://www.iso.org/standard/59766.html

**Batas metode.** ISO 1996-2 [13] memberi konteks pengukuran lingkungan, bukan prosedur sertifikasi alat. IEC 62585 [7] menjelaskan koreksi respons medan bebas untuk konteks uji standar. Modul ini tidak mengklaim ruangan biasa sebagai medan bebas. Angka jarak, volume awal, durasi penyaringan, dan titik prioritas dirancang untuk praktikum ini. ChatGPT membantu menyusun prosedur, tetapi bukan sumber spesifikasi atau bukti persyaratan terpenuhi.
