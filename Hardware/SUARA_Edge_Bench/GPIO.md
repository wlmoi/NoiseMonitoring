# GPIO SUARA · ESP32-S3 WROOM N16R8 CAM

Angka di bawah adalah **nomor GPIO ESP32-S3**, bukan nomor pin konektor FFC atau nomor pad modul. Peta mengikuti profil firmware ESP-0100. Cocokkan label PCB dan orientasi kontak FFC pada unit yang dipakai. [Profil firmware](../../ESP32/components/board_config/include/board_config.h) · [Peta sinyal kamera Freenove](https://docs.freenove.com/projects/fnk0102/en/latest/fnk0102/codes/Main/Preface.html#camera)

| GPIO | Fungsi pada SUARA | Sambungan atau status |
| --- | --- | --- |
| 0 | BOOT strap | Tombol BOOT bawaan. |
| 1 | I2S SD | `DOUT` INMP441 → ESP32. |
| 2 | GPS UART1 TX | ESP32 → RX GPS, opsional. Verifikasi fungsi bawaan PCB sebelum menyambung. |
| 3 | Strap | Biarkan bebas dari pull eksternal. |
| 4 | OV5640 SIOD | Data kontrol SCCB, lewat FFC. |
| 5 | OV5640 SIOC | Clock kontrol SCCB, lewat FFC. |
| 6 | OV5640 VSYNC | Sinkronisasi frame, lewat FFC. |
| 7 | OV5640 HREF | Sinkronisasi baris, lewat FFC. |
| 8 | OV5640 D2 / Y4 | Data DVP, lewat FFC. |
| 9 | OV5640 D1 / Y3 | Data DVP, lewat FFC. |
| 10 | OV5640 D3 / Y5 | Data DVP, lewat FFC. |
| 11 | OV5640 D0 / Y2 | Data DVP, lewat FFC. |
| 12 | OV5640 D4 / Y6 | Data DVP, lewat FFC. |
| 13 | OV5640 PCLK | Pixel clock dari kamera, lewat FFC. |
| 14 | GPS UART1 RX | TX GPS → ESP32. NMEA, 9600 baud, logika 3,3 V. |
| 15 | OV5640 XCLK | Clock 20 MHz dari ESP32, lewat FFC. |
| 16 | OV5640 D7 / Y9 | Data DVP, lewat FFC. |
| 17 | OV5640 D6 / Y8 | Data DVP, lewat FFC. |
| 18 | OV5640 D5 / Y7 | Data DVP, lewat FFC. |
| 19 | Native USB D− | Khusus USB Serial/JTAG. |
| 20 | Native USB D+ | Khusus USB Serial/JTAG. |
| 21 | Aux I2C SCL | Bus tambahan, nonaktif dalam konfigurasi saat ini. |
| 22–25 | Tidak tersedia | ESP32-S3 tidak menyediakan GPIO ini. |
| 26–32 | Flash / bus memori | Dicadangkan oleh profil N16R8. |
| 33–37 | Jalur Octal PSRAM | Dicadangkan oleh profil N16R8. |
| 38 | SDMMC CMD | Slot referensi, SDMMC nonaktif. |
| 39 | SDMMC CLK | Slot referensi, SDMMC nonaktif. |
| 40 | I2S SCK / BCLK | ESP32 → SCK INMP441. Jalur D0 slot SD referensi juga ada di pin ini, jadi lepaskan kartu untuk uji audio/kamera. |
| 41 | I2S WS / LRCLK | ESP32 → WS INMP441. |
| 42 | Belum dialokasikan | Cek skematik dan kontinuitas sebelum menggunakannya. |
| 43 | UART0 TX | Debug/ROM, dicadangkan. |
| 44 | UART0 RX | Debug/ROM, dicadangkan. |
| 45 | Strap VDD_SPI | Jangan ubah level saat boot. |
| 46 | Boot strap | Biarkan bebas dari pull eksternal. |
| 47 | Aux I2C SDA | Bus tambahan, nonaktif dalam konfigurasi saat ini. |
| 48 | LED status kandidat | Periksa keberadaan LED dan revisi PCB sebelum dipakai. |

INMP441 menggunakan VDD 3,3 V dan ground bersama. Ikat L/R ke GND untuk kiri atau 3,3 V untuk kanan. Untuk GPS, cek suplai sesuai breakout dan gunakan ground bersama. PWDN dan RESET kamera tidak dialokasikan oleh firmware. Pin daya FFC mengikuti konektor dan modul fisik.

GPIO yang dicadangkan dan pin strap mengikuti profil firmware dan dokumen vendor. Ketersediaan pada header bergantung pada PCB. [Datasheet ESP32-S3](https://documentation.espressif.com/esp32_s3_datasheet_en.pdf) · [Datasheet modul WROOM](https://documentation.espressif.com/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf)
