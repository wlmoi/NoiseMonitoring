# SUARA — Catatan Teknis Sistem ESP32-S3 dan Raspberry Pi (`ridwan.md`)

*Muhammad Ridwan Adrian · 30 November 2026 · Dokumentasi perangkat generasi sebelumnya, dari mikrofon hingga Grafana.*

---

## 1. Status dan ruang lingkup

- **Jalur pengukuran:** ESP32-S3 mengirim sampel audio lewat USB. Raspberry Pi mengubah sampel menjadi 31 nilai pita 1/3 oktaf, menghitung level total, dan menerbitkan hasil ke MQTT. Telegraf meneruskannya ke InfluxDB untuk ditampilkan di Grafana.
- **Temuan utama:** Spektrum latar di Grafana naik sekitar 3 dB per oktaf. Uji sintetis pada filter bank Python menghasilkan puncak yang benar untuk sinus 1 kHz dan kenaikan serupa untuk white noise. Catatan pengujian perangkat di [audit frekuensi](Software/sekar.md) melaporkan sampel nol dan bit acak pada input mikrofon dalam sesi pengujian lain.
- **Status verifikasi:** Penelusuran kode, pemeriksaan file PCB, perbandingan tangkapan layar, serta uji sintetis dilakukan secara offline. Hasil uji fisik yang dikutip berasal dari audit tersebut. Instalasi yang sedang berjalan, jalur catu daya eksternal, dan kalibrasi akustik unit perlu dikonfirmasi pada perangkat.

## 2. Diagram produk dan fungsi komponen

![Diagram keseluruhan SUARA, dari mikrofon dan GPS hingga Raspberry Pi, InfluxDB dan Grafana](docs/ridwan/01_product_overview.svg)

| Lembar | Isi |
|---|---|
| [01 · Produk lengkap](docs/ridwan/01_product_overview.svg) | Blok pengindraan, akuisisi, komputasi, komunikasi, penyimpanan, dan catu daya. |
| [02 · Sinyal dan pemrosesan](docs/ridwan/02_signals_and_processing.svg) | Arah sinyal I2S, USB, UART GPS, tombol kalibrasi, dan I2C untuk INA219. |
| [03 · Daya dan konektor](docs/ridwan/03_power_and_connectors.svg) | Jalur positif pada PCB, rel logika 3,3 V, dan susunan pad J1–J6. |
| [04 · Fungsi komponen](docs/ridwan/04_component_purposes.svg) | Fungsi komponen elektronik, kabel, dudukan, bagian boks, dan perangkat lunak. |

[Unduh keempat lembar sebagai PDF A3](docs/ridwan/Noise_Monitoring_Product_Diagrams.pdf). Gambar menunjukkan kelompok fungsional; posisi mekanis bersifat ilustratif. Garis putus-putus menandai hubungan yang jalur fisiknya perlu dikonfirmasi.

| Bagian | Komponen dan fungsinya |
|---|---|
| Pengindraan | **INMP441** mengubah tekanan suara menjadi audio digital I2S. Rumah dan dudukan mikrofon menahan modul dan menjaga akses ke port akustik. Identitas modul perlu dicocokkan dengan unit terpasang. |
| Akuisisi | **ESP32-S3 DevKitC-1 N8R2** yang tercantum pada PCB membaca audio, menjalankan ekualisasi mikrofon dan penghilang DC, serta menyusun frame USB. |
| Kontrol | **SW2 UP dan SW1 DOWN** memilih mode kalibrasi dan mengatur pengali amplitudo. ESP32 menyimpan nilai pengali dalam memori nonvolatil. |
| Posisi | **NEO-6M dan antena** menyediakan koordinat melalui UART Pi. U2 dan J7 ada pada skematik GPS, tetapi tidak ada pada layout PCB yang tersimpan. |
| Daya | **INA219** mengukur tegangan dan arus pada satu cabang. **D1/D2 1N5822** menggabungkan dua cabang pada `INPUT_PSD`. Baterai, PSD 1/2, relay dan sakelar tercatat di lembar dimensi, dengan pemetaan kabel eksternal yang masih perlu diverifikasi. |
| Pemrosesan dan tampilan | **Raspberry Pi** menghitung level suara dan menerbitkannya. **Modem/jaringan** menyediakan kemungkinan jalur uplink. **MQTT, Telegraf, InfluxDB dan Grafana** membawa, menyimpan, dan menampilkan satu hasil pengukuran. |

Pada PCB, `VIN` terhubung ke **3V3** ESP32, VCC logika INA219, dan J2 pin 2 untuk daya mikrofon. J3 berisi dua pad GND. J6 berisi dua pad `VCC_PB`. Gunakan peta pad pada lembar 03 dan cocokkan dengan orientasi papan sebelum menyambungkan kabel. Berkas desain tersedia di [Hardware](Hardware/).

## 3. Interaksi ESP32-S3 dan Raspberry Pi

```mermaid
flowchart LR
    MIC[INMP441] -->|I2S 48 kHz| ESP[ESP32-S3: ekualisasi dan penghilang DC]
    BTN[Tombol: pengali dan mode] --> ESP
    INA[INA219: tegangan dan arus] -->|I2C| ESP
    ESP -->|USB CDC: audio dan status| PI[Pi: pengali, filter 1/3 oktaf dan Leq]
    PI -.->|Host membuka dan membaca port| ESP
    GPS[NEO-6M] -->|UART terpisah| PI
    PI --> MQTT[MQTT lokal]
    MQTT --> TERM[Penampil terminal]
    MQTT --> T[Telegraf] --> DB[InfluxDB] --> G[Grafana]
```

1. **ESP32.** SCK menggunakan GPIO39, WS GPIO9, dan SD GPIO15. Firmware memilih kanal kiri, membaca pada 48 kHz, dan menyaring audio sebelum pengiriman. Pada INMP441, strap `L/R` rendah memilih kanal kiri. INA219 memakai SDA GPIO4 dan SCL GPIO5. [Firmware](Software/edge.cpp)
2. **USB.** Satu frame berisi **24.032 byte** dalam format little-endian: header 28 byte, 6.000 sampel `float32`, dan penanda akhir 4 byte. Header memuat penanda awal, waktu internal ESP32, dua koordinat yang saat ini dikirim sebagai nol, pengali kalibrasi, estimasi baterai, dan flag mode. Delapan frame mewakili satu detik audio. Port default Pi ialah `/dev/ttyACM0`. [Pengurai frame](Software/main.py)
3. **Pi.** Pi memeriksa penanda frame dan mengalikan sampel dengan pengali kalibrasi. Filter bank mengubah RMS tiap pita menjadi dB dan menghitung total tak terbobot serta total dengan koreksi A/C. GPS dibaca terpisah melalui UART Pi pada 9600 baud. [Kode Pi](Software/main.py) · [Helper filter](Software/octave_filter.py)
4. **Arah balik.** Pi membuka dan membaca koneksi USB. Firmware saat ini tidak menerima perintah aplikasi untuk mengubah mode, pengali, atau laju sampling. Field MQTT `calib_mode` melaporkan status yang berasal dari ESP32.

Tahan kedua tombol selama **2 detik** untuk masuk atau keluar dari mode kalibrasi. Saat mode ini aktif, UP/DOWN mengubah pengali sebesar `0.0625` per pelepasan. ESP32 tetap mengirim audio dengan format yang sama. Flag `0` membuat Pi melaporkan rata-rata energi setiap **60 detik analisis**, sedangkan flag `1` menghasilkan laporan setiap **1 detik analisis**. Pengali `1.0 → 1.0625` menaikkan level sekitar **0,53 dB** di seluruh pita, sehingga pengali tidak dapat mengoreksi kemiringan spektrum.

Dalam arsip handover, `sos-iir-filter.h` awalnya belum tersedia dan kemudian ditambahkan ke folder sumber lokal. Header tersebut berisi implementasi assembly filter. Pada pohon repo yang ditinjau, `Software/edge.cpp` merujuk header itu dan `Software/` belum memuat salinannya. Catatan ini tidak mencakup kompilasi ulang firmware.

## 4. Audit spektrum dan interpretasi

Pengujian lapangan yang dilaporkan menggunakan nada MATLAB 1 kHz melalui speaker laptop. Pita atas terbaca sekitar 10 dB atau lebih di atas 1 kHz. Regularitas kenaikan juga terlihat pada tangkapan layar ketika hanya ada suara latar.

| Pita | Latar di Grafana | Uji sinus 1 kHz sintetis |
|---:|---:|---:|
| 1 kHz | 86,99 dB | 93,98 dB |
| 2 kHz | 89,63 dB | 41,60 dB |
| 4 kHz | 92,01 dB | 30,67 dB |
| 8 kHz | 95,31 dB | 21,82 dB |
| 16 kHz | 98,33 dB | 15,05 dB |
| 20 kHz | 99,68 dB | 14,07 dB |

**Kenaikan latar 1–20 kHz adalah 12,69 dB**, dekat dengan 13,01 dB yang diharapkan untuk white noise pada pita dengan lebar proporsional terhadap frekuensi. Uji white noise sintetis pada filter bank menghasilkan kenaikan 12,99 dB. Angka uji sintetis memakai sinyal digital yang dimasukkan langsung ke Python, sehingga hanya menguji perilaku filter bank.

Pola tersebut konsisten dengan energi broadband yang dominan. Bentuk spektrum saja tidak menentukan asalnya. Audit perangkat [mencatat bit acak dan rentang sampel nol](Software/sekar.md) sehingga catu, sambungan SD, pemilihan kanal, atau kondisi modul mikrofon perlu diperiksa sebelum menafsirkan nilai dB sebagai suara latar. Untuk mengisolasi jalurnya, bandingkan satu hasil MQTT dengan bar Grafana pada waktu yang sama, lalu periksa frame audio bila selisih sudah muncul pada MQTT.

| Temuan kode awal | Dampak atau tindak lanjut |
|---|---|
| `MIC_OFFSET_DB = 0.0` | Audit repo menemukan beda sekitar **3,01 dB** akibat referensi RMS terhadap skala puncak. Koreksi ini menggeser semua pita. |
| Tabel koreksi C bergeser di frekuensi tinggi | Mempengaruhi **LCeq**. Kolom `freq_*` memuat pita tak terbobot. |
| Status filter dimulai ulang pada tiap detik | Audit repo melaporkan level pita rendah bisa terbaca sekitar **1,5 dB lebih rendah di 20 Hz**. |
| Input seluruhnya nol bisa menghasilkan LZeq sekitar 14,9 dB | Sebelum kalibrasi, validasi integritas sampel dan tandai data tidak valid. |

Rincian offset, tabel C, dan uji kontinuitas tersedia di [audit frekuensi](Software/sekar.md) dan [skrip audit](Software/audit_frequency.py). Prioritas pengujian ialah memastikan sinyal mikrofon valid, kemudian memeriksa respons dengan nada referensi dan membandingkan level dengan kalibrator atau sound level meter referensi.

## 5. Melihat 31 pita langsung di Pi

Biarkan aplikasi pengukuran berjalan. Jalankan penampil di terminal kedua pada Pi atau melalui SSH. Salin [view_octave_bands.py](docs/ridwan/view_octave_bands.py) ke direktori home Pi terlebih dahulu.

```bash
python3 ~/view_octave_bands.py
```

Penampil menggunakan `mosquitto_sub` dari paket `mosquitto-clients` dan menampilkan nilai dB tiap pita, LAeq, LCeq, LZeq, serta waktu pesan diterima. Dalam mode normal, pesan pertama dapat memerlukan sekitar satu menit. Penampil telah diuji secara offline dengan seluruh 31 field dari publisher, termasuk input yang tidak lengkap. Untuk melihat JSON asli, gunakan perintah berikut.

```bash
mosquitto_sub -h localhost -t kebisingan/alat1 -C 1
```

Untuk menyimpan pesan baru selama pengujian, jalankan perintah berikut di Pi. Waktu pada rekaman adalah waktu penerimaan MQTT. Riwayat yang sudah terkirim tersedia melalui InfluxDB sesuai retensi bucket. Berkas lokal dapat diambil dari Pi menggunakan `scp`.

```bash
mosquitto_sub -h localhost -t kebisingan/alat1 -F '%I %p' \
  | tee -a ~/noise_records.log
```

## 6. Referensi teknik

- **Perangkat keras:** [arsip PCB KiCad](Hardware/box_components.zip), [arsip CAD boks](Hardware/Desain_02_Ver_06.zip), [dimensi komponen](Hardware/Dimensi%20Komponen.xlsx).
- **Pengukuran:** [firmware ESP32](Software/edge.cpp), [program Pi](Software/main.py), [audit perangkat dan respons frekuensi](Software/sekar.md), [diagnostik sampel](Software/capture_raw.py).
- **Mikrofon:** [TDK/InvenSense INMP441, spesifikasi dan antarmuka digital I2S](https://product.tdk.cn/system/files/dam/doc/product/sw_piezo/mic/mems-mic/data_sheet/inmp441.pdf).


## 7. Penugasan Bang Ridwan untuk desain dashboard SUARA

**Penanggung jawab** Bang Ridwan

**Prioritas** Live Analyzer, dilanjutkan dashboard monitoring jarak jauh

Bang Ridwan, tolong rapikan tampilan dashboard SUARA supaya nyaman dipakai saat pengujian di lab dan mudah dibaca dari laptop maupun ponsel. Jadikan [Live Analyzer di ESP32](http://192.168.137.97/?view=clean) sebagai acuan saat berada di jaringan perangkat. Pertahankan logo SUARA dan struktur navigasi yang sudah dikenal tim.

### Yang perlu dikerjakan

- **Live Analyzer.** Jadikan LAeq dan waveform sebagai fokus utama. Buat interval dan satuan pengukuran mudah ditemukan. Tempatkan status mikrofon, koneksi, kalibrasi, dan kualitas data dekat dengan angka yang dipengaruhinya.
- **Waveform dan kontrol.** Tampilkan waveform otomatis sebagai jendela 10 detik. Pertahankan FFT, 1/3 oktaf, pencatatan 1 detik, review snapshot, ekspor CSV, dan akses Terminal. Saat sampel hilang atau alat putus, tampilkan jeda dan waktu pembaruan terakhir. Untuk sesi dengan gain estimasi pabrik, tampilkan status kalibrasi di dekat pembacaan dBA.
- **Dashboard jarak jauh.** Pakai gaya visual yang sama untuk ringkasan LAeq, LZeq, LCeq, tren terhadap waktu, status perangkat, histori dan CSV. Siapkan tampilan saat data baru, data lama, koneksi putus, dan histori kosong. Gunakan unit dan zona waktu yang terbaca.
- **Serah terima.** Perlihatkan screenshot Live Analyzer dan dashboard jarak jauh pada desktop dan ponsel. Sertakan satu contoh saat data masuk dan satu contoh saat data terputus. Uji kembali navigasi, grafik otomatis, histori, dan ekspor CSV dengan perangkat atau data uji yang diberi label.

### Arsitektur web

| Jalur | Alur data | Fungsi dan lokasi kode |
| --- | --- | --- |
| Dashboard lokal di ESP32 | INMP441 → ESP32-S3 → HTTP/WebSocket → browser satu jaringan | Firmware menghitung level, FFT, dan waveform. Halaman di `ESP32/web/` disajikan oleh `ESP32/components/web_server/`. Browser memakai `GET /api/metrics` dan `/ws/telemetry`. Waveform 10 detik, kalibrasi, rekaman, dan Terminal dilayani langsung oleh perangkat. |
| Dashboard histori di LAN | ESP32 `/api/metrics` → backend Node.js di laptop → SQLite → `/api/measurements` → browser | Backend di `suara-remote/server.mjs`, frontend di `suara-remote/public/`. ESP32 dan laptop backend harus satu jaringan. Akses browser melalui IP laptop pada port `8080`. Cara menjalankan ada di `suara-remote/README.md`. |
| Dashboard monitoring internet | ESP32 → Wi-Fi lokal → broker MQTTS → backend Node.js dengan SQLite persisten → HTTPS → browser | ESP32 mengirim metrik dari jaringan tempat alat dipasang. Backend berjalan terus di server dan melayani frontend lewat HTTPS. Jika frontend ditempatkan di Vercel, browser tetap mengambil data dari API HTTPS backend. Broker dan backend produksi masih perlu dipasang dan diuji dari jaringan lain. |

#### Batas pengembangan UI

- Lokasi perubahan utama untuk dashboard perangkat adalah `ESP32/web/index.html`, `styles.css`, `analyzer.js`, dan `waveform.js`. Firmware menyematkan aset web, jadi setelah aset berubah jalankan `python web/pack_assets.py` dari `ESP32` sebelum build firmware.
- Untuk dashboard jarak jauh, mulai dari `suara-remote/public/index.html`, `styles.css`, dan `app.js`. API histori menyediakan metrik dan penanda kualitas. Waveform audio mentah, Terminal, dan kontrol kalibrasi berada di dashboard lokal. Kata sandi dan token perangkat dikelola di sisi perangkat atau server.
- Verifikasi Live Analyzer di jaringan yang sama dengan ESP32. Untuk uji internet, buka frontend dari jaringan lain dan cocokkan waktu data yang tampil dengan waktu data diterima backend.

### Titik awal

Gunakan `william.md` untuk membaca hasil uji perangkat dan status deployment. Per 30 November 2026, pembaruan Live Analyzer dan folder `suara-remote/` tersedia pada salinan kerja pengembangan. Minta versi kode tersebut dari William jika belum muncul pada branch yang dipakai untuk desain.

## 8. Alur kode akuisisi dan pengukuran

Bagian ini mengikuti sistem ESP32–Pi di `Software/`. Firmware menjalankan akuisisi dalam `loop()`. Pi membagi pembacaan USB, analisis, GPS, dan publikasi ke proses terpisah agar pembacaan audio dapat berjalan ketika analisis atau pengiriman sedang berlangsung.

```mermaid
flowchart TD
    subgraph ESP["ESP32-S3 · edge.cpp"]
        A["setup: mulai USB dan I2C, baca pengali dari NVS"] --> B["mic_i2s_init: atur pin, 48 kHz, slot 32 bit"]
        B --> C["loop: baca tombol dan ambil 6000 sampel dengan i2s_read"]
        C --> D["MIC_CONVERT: geser 8 bit, ubah ke float32, jalankan EQ dan DC blocker"]
        D --> E["Serial.write: kirim frame audio dan status"]
    end
    subgraph PI["Raspberry Pi · main.py"]
        F["serial_reader_process: cek penanda lalu dekode sampel dan status"] -->|raw_queue| G["octave_leq_analyzer_process: kalikan gain, gabungkan 8 frame"]
        G --> H["OctaveFilterBank: resample, filter SOS, hitung RMS dan dB per pita"]
        H --> I["Hitung total; mode 0 merata-ratakan energi 60 detik, mode 1 melaporkan 1 detik"]
        I -->|result_queue| J["publisher_process: gabungkan hasil, lokasi, dan status"]
        K["gps_reader_process: baca NMEA GGA lewat UART"] --> J
    end
    E -->|USB CDC| F
    J --> L["MQTT: kebisingan/alat1"]
```

| Berkas | Bagian yang dipanggil | Peran dalam proyek |
|---|---|---|
| [Firmware `edge.cpp`](Software/edge.cpp) | `mic_i2s_init()`, `setup()`, `loop()`, `MIC_CONVERT` | Mengatur I2S, membaca tombol dan INA219, menjalankan filter melalui `sos-iir-filter.h`, dan mengirim audio bersama pengali, baterai, dan mode. |
| [Program Pi `main.py`](Software/main.py) | `main()`, `serial_reader_process()`, `octave_leq_analyzer_process()`, `publisher_process()` | Membaca frame USB, menghitung level per pita dan Leq total, lalu menerbitkan JSON. `gps_reader_process()` memasok lokasi melalui UART Pi. |
| [Helper `octave_filter.py`](Software/octave_filter.py) | `getansifrequencies()`, `_downsamplingfactor()` | Menyediakan frekuensi tengah, batas pita, dan faktor penurunan laju sampel untuk filter bank pada Pi. |
| [Contoh `penjumlahan_log.py`](Software/penjumlahan_log.py) | `hitung_total_desibel()` | Contoh terpisah penjumlahan level dalam domain energi. Jalur pengukuran Pi melakukan perhitungan sendiri di `main.py`. |
| [Audit frekuensi](Software/audit_frequency.py) dan [penampil terminal](docs/ridwan/view_octave_bands.py) | Uji digital dan langganan MQTT | Audit menguji filter serta pembobotan. Penampil membaca hasil publikasi untuk memeriksa 31 pita yang dikirim ke jalur penyimpanan. |

Pada firmware **standalone**, perhitungan DSP dan penyajian data pindah ke ESP32. Direktori `ESP32/` berisi varian ESP-IDF, sedangkan sketch Arduino V7 memisahkan konfigurasi pin, DSP, dan tugas akuisisi. Alur web dan penyimpanan jarak jauh dirangkum pada bagian 7. [Varian ESP-IDF](ESP32/README.md) · [Sketch Arduino V7](ESP32/arduino/SUARA_ESP32S3_V7/SUARA_ESP32S3_V7.ino) · [DSP Arduino V7](ESP32/arduino/SUARA_ESP32S3_V7/acoustic_dsp.h)

## 9. Sambungan INMP441 ke ESP32-S3

ESP32 bertindak sebagai **master I2S** dengan mengirim dua clock. `SCK` menentukan saat tiap bit dibaca, sedangkan `WS` menandai slot kiri dan kanan. Mikrofon mengirim sampel bertanda 24 bit melalui `SD`. Pada 48 kHz, antarmuka INMP441 mengharapkan 64 siklus SCK per frame stereo, sehingga target pengukuran clock adalah **WS 48 kHz** dan **SCK 3,072 MHz**. Bit paling signifikan muncul satu siklus SCK setelah awal slot. [Datasheet INMP441, hlm. 8 dan 11–12](https://product.tdk.cn/system/files/dam/doc/product/sw_piezo/mic/mems-mic/data_sheet/inmp441.pdf)

| Label INMP441 | Sambungan pada ESP32–Pi | Pad pada PCB box_components | Fungsi |
|---|---|---|---|
| `SCK` / `BCLK` | GPIO39 → mikrofon | J1 pin 3 (`SCK_MIC`) | Clock bit dari ESP32. |
| `WS` / `LRCLK` | GPIO9 → mikrofon | J1 pin 2 (`WS_MIC`) | Menentukan slot kiri atau kanan. |
| `SD` / `DOUT` | Mikrofon → GPIO15 | J2 pin 3 (`SD_MIC`) | Mengirim kata PCM dari mikrofon ke ESP32. |
| `VDD` | `3V3` | J2 pin 2 (`VIN`) | Catu 3,3 V untuk breakout. |
| `GND` | GND bersama | J1 pin 1 dan J2 pin 1 | Referensi tegangan dan clock. |
| `L/R` | Hubungkan ke GND pada breakout | Strap lokal | Memilih slot kiri untuk konfigurasi `ONLY_LEFT`. |

Pin PCB dan konstanta firmware di atas berlaku pada **sistem ESP32–Pi**. Arduino V7 untuk **ESP32-S3 N16R8 CAM** mendefinisikan `SCK=GPIO40`, `WS=GPIO41`, dan `SD=GPIO1`. Cocokkan firmware dan papan yang sedang dipakai sebelum merangkai. [Pin firmware awal](Software/edge.cpp#L20-L31) · [Layout PCB](Hardware/box_components/box_components.kicad_pcb) · [Pin Arduino V7](ESP32/arduino/SUARA_ESP32S3_V7/pin_config.h#L22-L29)

Saat `SD` dilepas oleh mikrofon, jalur berada pada impedansi tinggi. Resistor **100 kΩ dari SD ke GND** memberi level yang terdefinisi pada saat itu. Periksa apakah breakout sudah memasangnya. Pada chip tanpa breakout, `CHIPEN` harus tinggi dan `VDD` perlu kapasitor bypass 100 nF ke GND di dekat chip. [Datasheet INMP441, hlm. 8 dan 11](https://product.tdk.cn/system/files/dam/doc/product/sw_piezo/mic/mems-mic/data_sheet/inmp441.pdf)

## 10. Contoh uji breadboard dan data yang diterima ESP32

Contoh ini menggunakan **ESP32-S3 DevKitC-1** dengan pin firmware awal, breakout INMP441, breadboard, jumper pendek, dan kabel USB data ke laptop. Siapkan resistor 100 kΩ bila breakout belum memiliki pull-down pada SD. Gunakan catu 3,3 V dari ESP32. Pasang rangkaian dengan USB terlepas dan cocokkan setiap label breakout dengan baris pada gambar.

![Peta breadboard yang menunjukkan lima kabel dari ESP32, strap L/R ke GND, dan resistor pull-down SD](docs/ridwan/05_inmp441_breadboard.svg)

Gambar menggunakan baris 1–6 sebagai contoh. Jumper dari ESP32 masuk ke sisi A dan pin mikrofon ke sisi E pada baris yang sama. Jika urutan pin breakout berbeda, gunakan jumper untuk memetakan labelnya. Papan pengembangan dapat berada di samping breadboard.

### Menjalankan uji dan mengambil sampel

1. Buka [sketch uji breadboard](docs/ridwan/inmp441_breadboard/inmp441_breadboard.ino) di Arduino IDE. Simpan dalam folder `inmp441_breadboard` dengan nama file yang sama. Pilih **ESP32S3 Dev Module** pada Arduino-ESP32 **2.0.17** dan aktifkan **USB CDC On Boot** jika memakai port USB native. Gunakan papan uji karena upload akan mengganti firmware di papan yang dipilih.
2. Buka Serial Monitor pada **115200**, putar sinus **1 kHz** dengan volume sedang, lalu kirim huruf `c` saat nada stabil. ESP32 mencetak **96 frame I2S**, setara dengan **2 ms** pada 48 kHz. Ulangi dengan nada mati untuk membandingkan bentuk sinyal. Bunyi tepuk tangan juga dapat digunakan untuk melihat perubahan amplitudo.
3. Bandingkan `pcm24_0` dan `pcm24_1`. Keduanya adalah posisi dalam buffer stereo, sehingga identifikasi slot aktif dari respons terhadap nada. Dengan strap `L/R` rendah, slot kiri membawa sinyal. Slot lain seharusnya rendah atau mendekati nol bila pull-down berfungsi.

```mermaid
flowchart LR
    A["Nada 1 kHz ke port akustik"] --> B["INMP441: tekanan suara menjadi kata PCM24"]
    B -->|SD, GPIO15| C["ESP32: dua kata 32 bit per frame I2S"]
    C --> D["Geser kanan 8 bit untuk memperoleh sampel bertanda"]
    D --> E["Serial Monitor: waktu relatif, kata hex, dan nilai desimal"]
    D --> F["Firmware proyek: EQ, DC blocker, lalu frame USB ke Pi"]
```

### Membaca hasil

Contoh CSV di bawah dibuat dari **sinus sintetis** 1 kHz dengan amplitudo 12.000 hitungan. Kolom `t_us` dihitung dari indeks frame dan laju 48 kHz. Untuk ilustrasi, posisi 0 memuat sinyal dan posisi 1 bernilai nol.

```csv
frame,t_us,word_0_hex,pcm24_0,word_1_hex,pcm24_1
0,0.000,00000000,0,00000000,0
1,20.833,00061E00,1566,00000000,0
2,41.667,000C2200,3106,00000000,0
12,250.000,002EE000,12000,00000000,0
24,500.000,00000000,0,00000000,0
36,750.000,FFD12000,-12000,00000000,0
```

![Contoh sintetis sampel PCM pada 48 kHz, dengan dua siklus sinus 1 kHz pada slot aktif](docs/ridwan/06_inmp441_sample_example.svg)

Satu periode 1 kHz mencakup sekitar **48 sampel**. Misalnya, `0x002EE000 >> 8` menghasilkan `12000`, sedangkan `0xFFD12000` sebagai kata bertanda menghasilkan `-12000` setelah digeser. Nilai tersebut adalah hitungan PCM. Pada perangkat proyek, nilai dB baru dihitung di Pi setelah audio melewati filter ESP32 dan pengali kalibrasi.

Jika dua posisi tetap nol saat nada diputar, periksa VDD–GND pada breakout, kontinuitas `SD`, dan clock `SCK`/`WS` bila tersedia logic analyzer. Jika muncul lonjakan acak tanpa respons yang mengikuti nada, periksa ground bersama, pull-down SD, dan panjang jumper. [Catatan diagnostik mikrofon](Software/sekar.md)

**Verifikasi contoh:** sketch berhasil dikompilasi dengan Arduino-ESP32 2.0.17 untuk ESP32-S3. Rangkaian dan pembacaan mikrofon fisik belum diuji untuk contoh ini.

## 11. Usulan peningkatan dari sistem kelompok sebelumnya

**Prioritas pengembangan adalah menambahkan kamera untuk mengenali jenis kendaraan yang melintas.** Sistem awal sudah dapat mengukur bising dan menyajikan spektrum. Kamera menambah informasi jenis kendaraan, arah lintasan, dan jumlah kendaraan per interval pengukuran. Pengujian deteksi pada video lapangan dan validasi data audio dapat berjalan paralel sebelum kedua hasil digabungkan.

### Deteksi jenis kendaraan dan pencatatan lintasan

1. Tempatkan kamera dengan pandangan tetap ke lajur yang dipantau. Tentukan area analisis dan garis hitung dari rekaman lokasi pemasangan. Sesuaikan sudut dan jarak agar kendaraan jauh masih cukup besar pada gambar.
2. Deteksi kendaraan pada setiap frame, lalu lacak objek antar-frame. Catat satu peristiwa ketika lintasan melintasi garis hitung dalam arah yang ditetapkan. Langkah ini mengurangi penghitungan ganda ketika kendaraan yang sama muncul pada banyak frame.
3. Gunakan empat kelas proyek, yaitu **sepeda motor, mobil, van, dan kendaraan berat**. Tetapkan definisi van untuk kendaraan seperti angkot, minibus, dan MPV sebelum anotasi. Simpan hasil meragukan sebagai `unknown` agar dapat diperiksa. Model COCO bawaan pada B200 mengelompokkan kendaraan tanpa kelas van tersendiri. [Alur deteksi dan penghitungan B200](B200/Traffic-CV/README.md#32-detect-vehicles-with-yolo11n)
4. Gunakan pipeline **YOLO dan ByteTrack** di B200 sebagai pembanding pada rekaman yang sama, kemudian ukur versi **OV5640 dan ESP32-S3** bila perangkat harus bekerja mandiri. Uji prototipe klasifikasi pada kotak beranotasi sudah tersedia. Deteksi dan hitungan lintasan pada perangkat tetap perlu dibandingkan dengan anotasi video lapangan. [Benchmark empat kelas](ComputerVision.md) · [Implementasi kamera dan tracker ESP32](Cv_esp32.md)

```mermaid
flowchart LR
    A["Kamera: frame dengan waktu tangkap"] --> B["Deteksi kelas dan pelacakan"]
    B --> C["Peristiwa lintasan: waktu, kelas, arah, skor"]
    D["Mikrofon: sampel dan status kualitas"] --> E["LAeq 1 detik dengan awal dan akhir interval"]
    C --> F["Cocokkan waktu dan lokasi pengukuran"]
    E --> F
    F --> G["Grafik LAeq dan jumlah kendaraan per kelas"]
```

### Menggabungkan data kamera dan bising

Catat waktu tangkap frame dan waktu mulai/akhir jendela akustik dengan acuan jam yang sama. Jika keduanya dicatat pada perangkat berbeda, sinkronkan waktu dan ukur selisihnya sebelum uji. Simpan ID sesi, status sinkronisasi, dan kualitas data agar rekaman dari beberapa pengujian dapat dibandingkan. Pertahankan LAeq 60 detik untuk tren dan gunakan **LAeq 1 detik di luar mode kalibrasi** untuk meninjau lintasan kendaraan dengan lebih rinci.

Untuk tiap lintasan, simpan waktu, kelas, skor, arah, dan ID lintasan dalam sesi. Di dashboard, tampilkan penanda lintasan di atas grafik LAeq dan hitungan per kelas pada interval yang dipilih. Contohnya, ketika satu motor melintasi garis saat LAeq naik, tampilkan kedua kejadian pada waktu yang sama. Jika beberapa kendaraan melintas bersamaan, hasil menunjukkan hubungan waktu dengan tingkat kebisingan gabungan. Penetapan kontribusi dB tiap kendaraan memerlukan metode pengukuran tambahan. [Arsitektur dashboard dan telemetri](#arsitektur-web)

### Perbaikan pendukung dan cara membuktikannya

| Prioritas | Perbaikan | Cara memeriksa |
|---|---|---|
| Utama | **Deteksi dan hitung kendaraan di lapangan.** Pakai kamera tetap, area analisis, pelacakan, dan garis hitung. | Pisahkan sesi latih, validasi, dan uji. Bandingkan kelas serta lintasan dengan anotasi manual pada kondisi terang, redup, padat, dan saat kendaraan saling menutupi. Laporkan precision, recall, F1 per kelas, dan selisih hitungan tiap kelas. Target Macro F1 ≥ 90% pada dokumen ESP32 berlaku untuk deteksi empat kelas di rekaman nyata. [Protokol uji kamera](ComputerVision.md#target-dan-metode-evaluasi) |
| Prasyarat penggabungan | **Pulihkan dan validasi audio.** Periksa catu, konektor, jalur I2S, dan tangkapan sampel. Terapkan koreksi DSP berdasarkan audit untuk versi yang diuji. | Periksa respons pada nada uji, hitung frame yang hilang, dan bandingkan dengan kalibrator akustik atau sound level meter referensi. Tampilkan sampel nol, korup, atau hilang sebagai data tidak valid. [Audit jalur audio awal](Software/sekar.md) |
| Integrasi | **Sinkronkan waktu dan uji beban gabungan.** Jalankan kamera, akuisisi audio, dan pengiriman data dalam satu sesi. | Ukur FPS, latensi inferensi, selisih waktu kamera–audio, serta frame dan sampel audio yang hilang. Bandingkan sesi audio saja dengan sesi saat kamera dan Wi-Fi aktif. [Rencana verifikasi ESP32](Cv_esp32.md) |
| Operasional | **Perjelas status data dan simpan hasil lokal.** Catat waktu ukur, status kalibrasi, kualitas, dan waktu pembaruan terakhir. Simpan metrik dan kejadian kendaraan untuk ekspor CSV. | Uji koneksi terputus, pemulihan koneksi, dan restart. Periksa apakah rekaman lokal tetap dapat diambil, dan apakah dashboard menandai data lama serta celah saat perangkat offline. [Sistem tampilan saat ini](#5-melihat-31-pita-langsung-di-pi) |

**Demo pertama dapat memakai satu lokasi dan satu kamera tetap.** Tampilkan deteksi dan hitungan berdasarkan kelas, grafik LAeq, serta contoh ekspor berisi waktu dan kelas kendaraan. Sertakan hitungan manual dan catat lintasan yang terlewat atau salah kelas agar hasil demo dapat diperiksa.
