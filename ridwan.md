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
