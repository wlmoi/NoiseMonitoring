# SONOMETRI — Anggaran Penyimpanan 62 Hari (`STORAGE_BUDGET.md`)

> **Kalkulator Reproducible**: [`tools/storage_budget_calc.py`](tools/storage_budget_calc.py)  
> **Output JSON Terverifikasi**: [`evidence/storage_budget_calc.json`](evidence/storage_budget_calc.json)  
> **Target Reguler**: $62\text{ hari} \times 24\text{ jam} \times 3600\text{ s} / 10\text{ s} = \mathbf{535.680\text{ rekaman}}$  
> **Konvensi Satuan**: `B` = byte eksak, `MB` = $10^6\text{ B}$, `MiB` = $2^{20} = 1.048.576\text{ B}$, `GB` = $10^9\text{ B}$.

---

## 1. Kapasitas Perangkat vs Kapasitas Efektif Partisi

Flash **16 MiB (`16,777 MB`) adalah kapasitas total chip NOR Flash**, **bukan** kapasitas log. Pada tabel partisi Arduino terverifikasi (`app3M_fat9M_16MB`), partisi data (`ffat` di-mount LittleFS) hanya `0x9E0000`:

| Lapisan Memori | Bytes (`B`) | `MB` ($10^6$) | `MiB` ($2^{20}$) | `GB` ($10^9$) | Keterangan |
| :--- | ---: | ---: | ---: | ---: | :--- |
| Chip NOR Flash ESP32-S3-N16R8 | `16.777.216` | `16,777` | `16,000` | `0,0168` | Total chip (boot, nvs, app0, app1, ffat, coredump) |
| Partisi `ffat` (LittleFS) Mentah | `10.354.688` | `10,355` | `9,875` | `0,0104` | `2.528` blok erase @ `4.096 B` |
| Cadangan Metadata LittleFS (~4% + 2 SB) | `425.984` | `0,426` | `0,406` | `0,0004` | `104` blok (superblock, metadata pairs, CTZ skip-list) |
| Cadangan Wear-Leveling & Rotasi (8%) | `831.488` | `0,831` | `0,793` | `0,0008` | `203` blok ruang bebas wajib agar CoW tidak macet |
| **Kapasitas Efektif LittleFS (`Usable`)** | **`9.097.216`** | **`9,097`** | **`8,676`** | **`0,0091`** | **`2.221` blok efektif tanpa mengubah partisi** |
| Kartu microSDHC 32 GB FAT32 (`Usable`) | `31.138.512.896` | `31.138,513` | `29.696,000` | `31,1385` | Konservatif `29,0 GiB` usable, cluster `32 KiB` |

---

## 2. Perbandingan Skema Payload (535.680 Rekaman / 62 Hari)

| Skema | Payload/Rec | Ukuran Chunk | Efektif/Rec | Payload Mentah 62h | Logis (+Hdr/CRC) 62h | Alokasi LittleFS (+90 Reboot) | Muat di LittleFS (`8,676 MiB`)? | Margin / Retensi Maks LittleFS |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **`SNM1` 14 B Chunked (DIPILIH)** | **14 B** | `884 B` (60 rec) | **`14,733 B`** | `7.499.520 B` (`7,500 MB` / `7,152 MiB`) | `7.892.352 B` (`7,892 MB` / `7,527 MiB`) | **`7.905.280 B`** (`7,905 MB` / `7,539 MiB`) | **YA (LULUS)** | **`+1,137 MiB` / `71,35 hari`** |
| Kandidat 16 B Chunked | 16 B | `1.004 B` (60 rec) | `16,733 B` | `8.570.880 B` (`8,571 MB` / `8,174 MiB`) | `8.963.712 B` (`8,964 MB` / `8,548 MiB`) | `8.978.432 B` (`8,978 MB` / `8,562 MiB`) | YA (margin tipis) | `+0,113 MiB` / `62,82 hari` |
| V7 Legacy 96 B Flat | 96 B | `96 B` (1 rec) | `96,000 B` | `51.425.280 B` (`51,425 MB` / `49,043 MiB`) | `51.425.280 B` (`51,425 MB` / `49,043 MiB`) | `51.433.472 B` (`51,433 MB` / `49,051 MiB`) | **TIDAK MUAT** | Defisit `-40,375 MiB` / hanya `10,97 hari` |

---

## 3. Evaluasi Terpisah: Tanpa SD vs Dengan microSD 32 GB FAT32

### 3.1 Mode Tanpa microSD (`SONOMETRI_ENABLE_SDMMC = 0`)
- **Penyimpanan Primer**: Ring file biner `SNM1` di LittleFS (`/snm1_ring.bin`, maksimum `8.928` slot chunk = `535.680` rekaman = tepat `62,0` hari, plus cadangan `1,137 MiB` bebas).
- **Laju Tulis & Aus Flash (*Wear*)**:
  - Data logis per hari: `127.296 B/hari` (`124,3 KiB/hari`).
  - Flush per chunk (`60` rekaman = 10 menit, atau `144` flush/hari) → tulis fisik LittleFS `~1.152 KiB/hari` (asumsi *write amplification* `2×` blok 4 KiB).
  - Siklus P/E partisi per tahun: **`~41,6 siklus/tahun`** vs daya tahan NOR Flash tipikal `100.000` siklus → aman jauh di atas umur operasi perangkat.
- **Kebijakan Kehilangan Daya (*Power-Loss Exposure*)**:
  - Mode hemat-wear default: buffer RAM maks 60 rekaman (worst-case kehilangan saat listrik mati mendadak = `≤ 600 s`).
  - Mode *safe-flush* (direkomendasikan untuk uji bench/lapangan): commit parsial ke LittleFS setiap `6` rekaman (`60 s`) atau saat perintah `flush`/`shutdown`, sehingga kehilangan data terburuk saat putus daya mendadak **`≤ 60 detik`** dengan keausan tetap `< 420 siklus/tahun`.
- **Ekspor Mandiri**: Seluruh data dapat diunduh langsung sebagai CSV RFC 4180 melalui HTTP lokal (`http://<IP>/api/export/10s.csv`) ke HP atau laptop **tanpa server pusat**.

### 3.2 Mode Dengan microSD (`SONOMETRI_ENABLE_SDMMC = 1`, microSDHC 32 GB FAT32)
- **Strategi**: **LittleFS tetap sumber reguler primer**, dan **microSD 32 GB FAT32 menjadi salinan asinkron *deduplicated*** dengan `record_id` & `chunk_crc32` identik (cursor `sd_synced_record_id` disimpan di NVS).
- **Kapasitas microSD**: 62 hari salinan biner + ekspor CSV penuh = **`85.800.064 B` (`85,800 MB` / `81,825 MiB` / `0,0858 GB`)** — hanya `0,275%` dari kartu 32 GB (proyeksi kapasitas `> 60 tahun`).
- **Batas Backfill**: Jika microSD dilepas selama penuh 62 hari (`8.928` chunk = `7,892 MB`), saat kartu dipasang kembali seluruh antrean tersalin dalam **`~39,5 detik`** pada kecepatan tulis konservatif `200 kB/s`.
- **Perilaku Kegagalan & Anti-Autoformat**:
  - **SD absen / dilepas**: Akuisisi & LittleFS berjalan normal 100%; UI menampilkan status `SD: TERTUNDA (backfill N chunk)`.
  - **SD gagal tulis / penuh**: Tidak ada auto-format pada LittleFS maupun SD! Rekaman tetap aman di LittleFS, status berubah `SD: GAGAL` atau `SD: PENUH`, retry memakai *exponential backoff* (`10 s → 60 s`), dan verifikasi baca-balik CRC32 dilakukan sebelum `sd_synced_record_id` dinaikkan.
  - **Tidak pernah melaporkan `TERSIMPAN_SD` sebelum flush + verifikasi ukuran/CRC32 sukses.**
