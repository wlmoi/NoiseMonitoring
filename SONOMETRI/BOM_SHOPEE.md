# SONOMETRI — Bill of Materials & Referensi Shopee (`BOM_SHOPEE.md`)

> [!IMPORTANT]
> **Catatan Audit Pengadaan:**
> - **TIDAK ADA** transaksi, checkout, atau pembelian otomatis yang dilakukan.
> - Referensi Shopee adalah acuan belanja, **bukan pengganti datasheet resmi pabrikan**.
> - **Harga & stok aktual TIDAK ditampilkan/dikarang** karena agen tidak melakukan scrape live ke e-commerce pada sesi ini; status dicatat eksplisit sebagai `PERLU CEK LIVE (BELUM DIVERIFIKASI)`.
> - Sebelum membeli komponen baru, **audit dulu hardware yang sudah dimiliki** oleh pengguna (lihat kolom Status Kepemilikan).

---

## 1. Inventaris Hardware yang Sudah Dimiliki (Berdasarkan Bukti Workspace)

| Komponen | Status Kepemilikan (Bukti) | Tindakan |
|---|---|---|
| **ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100)** | **SUDAH DIMILIKI** (terbukti diuji pada firmware V7, log kompilasi & penggunaan lapangan) | Gunakan unit existing terlebih dahulu; pembelian baru hanya untuk cadangan / unit ke-2 |
| **Modul Mikrofon INMP441** | **SUDAH DIMILIKI** (teruji aktif pada `GPIO40/41/1` di V7) | Gunakan unit existing untuk `MIC-0M`; beli tambahan hanya untuk membuat kepala eksternal `MIC-1M/10M` |
| **OLED 1.3" SH1106 I²C** | **SUDAH DIMILIKI** (teruji aktif pada `GPIO47/21` di V7) | Gunakan unit existing |
| **Baseboard 38-pin (kandidat milik pengguna)** | **PERLU KONFIRMASI FISIK** (disebutkan sebagai kandidat milik pengguna) | Lakukan uji kontinuitas daya mati ([HARDWARE_AND_MIC_MODES.md §4](file:///D:/NoiseMonitoring/NoiseMonitoring/SONOMETRI/HARDWARE_AND_MIC_MODES.md)) sebelum membeli ulang |
| **MicroSDHC 32 GB FAT32** | **BELUM TERKONFIRMASI** (V7 berjalan tanpa SD) | Periksa apakah sudah punya kartu 32 GB Class 10/U1 sebelum checkout |
| **Box IP54/IP65 bergasket & Cable Gland** | **BELUM TERKONFIRMASI** | Perlu ukuran dalam bersih setelah pengukuran PCB fisik |

---

## 2. Daftar Kandidat Shopee & Kriteria Kecocokan Teknis

| No | Item / Fungsi | Varian / SKU Target | URL Langsung Shopee | Spesifikasi Penentu Kecocokan | Tanggal Audit & Harga/Stok | Sudah Dimiliki? | Alternatif Aman |
|---|---|---|---|---|---|---|---|
| 1 | **Baseboard Ekspansi 38-Pin** | Varian `280010181120` (38-pin expansion) | https://shopee.co.id/product/14439227/41950131001 | Wajib tepat **38 pin (2×19)**, pitch `2.54 mm`, **jarak antar-baris identik** dengan ESP32-S3 CAM milik pengguna, pemetaan `5V/3V3/GND` identik (WAJIB cek kontinuitas daya mati!) | `2026-12-10` — Harga/Stok: `PERLU CEK LIVE (BELUM DIVERIFIKASI)` | Kandidat milik pengguna (cek fisik dulu) | Perfboard/protoboard 5×7 cm + header female `2×19` + terminal blok (paling aman dari salah pinout!) |
| 2 | **ESP32-S3 WROOM N16R8 CAM** | **Wajib varian OV5640 / SKU ESP-0100 (N16R8: 16 MB Flash, 8 MB OPI PSRAM)** | https://shopee.co.id/product/62956347/26411607152 | Modul `ESP32-S3-WROOM-1-N16R8`, kamera `OV5640` (bukan OV2640 bila butuh kesamaan V7), slot microSD onboard (konfirmasi pin `38/39/40`), dual USB-C | `2026-12-10` — Harga/Stok: `PERLU CEK LIVE (BELUM DIVERIFIKASI)` | **Ya (1 unit aktif V7)** — beli hanya jika butuh cadangan | Freenove ESP32-S3-WROOM CAM N16R8 resmi (pinout terdokumentasi penuh) |
| 3 | **Mikrofon Digital MEMS INMP441** | Modul breakout `INMP441` 6-pin (`VDD, GND, SD, WS, SCK, L/R`) | https://shopee.co.id/product/65450634/44669365245 | Catu `1.8–3.3 V` (JANGAN 5 V), sensitivitas nominal `-26 dBFS @ 94 dB SPL`, omnidirectional, bottom-port MEMS, ditambah resistor eksternal `100 kΩ` pull-down di `SD` | `2026-12-10` — Harga/Stok: `PERLU CEK LIVE (BELUM DIVERIFIKASI)` | **Ya (1 unit aktif V7)** — beli 1–2 unit lagi untuk kepala `MIC-1M/10M` | `ICS-43434` (I²S 24-bit kompatibel dengan koreksi sensitivitas di NVS) |
| 4 | **Kartu MicroSDHC 32 GB** | **Lexar microSDHC 32 GB** (Class 10 / U1 / A1, format **FAT32**) | https://shopee.co.id/product/42013774/12274395251 | Kapasitas `≤ 32 GB` (standar SDHC native FAT32 tanpa format exFAT), kecepatan tulis stabil ≥ 10 MB/s, kompatibel mode SDMMC 1-bit `3.3 V` | `2026-12-10` — Harga/Stok: `PERLU CEK LIVE (BELUM DIVERIFIKASI)` | Cek milik sendiri dahulu | SanDisk Ultra / Industrial Endurance microSDHC 32 GB (lebih tahan siklus tulis panjang) |
| 5 | **Box Enclosure Bergasket** | Kotak proyek ABS/PC dengan **seal gasket karet** | https://shopee.co.id/product/1256135134/40405185934 | Dimensi dalam bersih harus memuat PCB ESP32-S3 (+ baseboard jika dipakai), baterai/powerbank, jendela kamera OV5640, ruang antena Wi-Fi (jangan logam), akses microSD, dan bukaan cable gland | `2026-12-10` — Harga/Stok: `PERLU CEK LIVE (BELUM DIVERIFIKASI)` | Belum terkonfirmasi | Box ABS IP65 ukuran `158×90×60 mm` atau `115×90×55 mm` (sesuaikan setelah ukur dimensi fisik PCB + baterai) |
| 6 | **Cable Gland Tahan Cuaca** | **PG7 / PG9 / M12** nilon bergasket + mur pengunci | https://shopee.co.id/product/51364444/26624925266 | Rentang diameter kabel harus pas dengan kabel daya USB (`3–6.5 mm` untuk `PG7`) dan kabel STP Cat5e/6 untuk `MIC-1M/10M` (`5–7 mm` untuk `PG9` / `M16`) | `2026-12-10` — Harga/Stok: `PERLU CEK LIVE (BELUM DIVERIFIKASI)` | Belum terkonfirmasi | Konektor panel-mount tahan air `GX16-8` / `M12 8-pin IP67` (untuk kepala mic bongkar-pasang) |

---

## 3. BOM Tambahan Wajib untuk Jalur Diferensial `MIC-1M / MIC-10M` & Mekanik

| No | Komponen | Spesifikasi Teknis | Jumlah | Keterangan |
|---|---|---|---|---|
| 7 | **IC TX/RX Diferensial 3.3 V** | 2× `SN65LVDS31` (Quad LVDS Driver) + 2× `SN65LVDS32` (Quad LVDS Receiver) atau `AM26LV31` / `AM26LV32` | 1 pasang/link | 1 pasang di node utama, 1 pasang di kepala mikrofon |
| 8 | **Resistor Terminasi & Pull-Down** | `100 Ω 1%` (3 pcs), `100 kΩ` pull-down `I2S_SD` (2 pcs) | 1 set | Wajib untuk integritas sinyal diferensial 1–10 m & kestabilan `INMP441` |
| 9 | **LDO 3.3 V Low-Noise Kepala Mic** | `MCP1700-3302E` / `AP2112K-3.3` + `10 µF` & `100 nF` X7R | 1 set | Menurunkan `5 V` kabel ke `3.3 V` bersih tepat di kepala mikrofon |
| 10 | **Kabel STP Cat5e/Cat6** | 4-pair shielded twisted pair `24 AWG` tembaga murni (bukan CCA!) | 1 m & 10 m | `NVP ≥ 0.66` (lebih baik `≥ 0.72` untuk `MIC-10M`) |
| 11 | **Membran Akustik Hidrofobik (ePTFE)** | Stiker/vent akustik IP54/IP67 diameter `6–10 mm` | 2 pcs | Melindungi port mikrofon `MIC-0M` / kepala eksternal dari cipratan & debu; **wajib uji respons akustik sebelum-sesudah pemasangan** |
| 12 | **Jendela Kaca/Akrilik Kamera + O-Ring** | Akrilik bening `2 mm` + seal silikon tipis | 1 set | Untuk bukaan lensa `OV5640` tanpa mengorbankan target IP54 |
| 13 | **Baut M3 + Brass Standoff + Filamen PETG/ASA** | M3×8 mm stainless, heat-set insert M3, filamen PETG/ASA untuk dudukan internal | 1 set | Mencetak internal tray, tutup port `MIC-0M`, dan strain relief `MIC-1M/10M` |
