# SONOMETRI — Kontrak Data & Spesifikasi Format Biner/CSV (`DATA_FORMAT.md`)

> **Versi Format**: `SNM1` (`format_version = 1`)  
> **Endianness**: **Little-Endian (LE)** eksplisit untuk semua bilangan bulat multi-byte dan IEEE-754 float (serialisasi byte-per-byte tanpa bergantung pada `sizeof(struct)` maupun padding kompiler).  
> **Interval Reguler**: **10 detik** (`80` blok × `125 ms` = `480.000` sampel @ `48.000 Hz`). **Tidak** menyimpan audio PCM mentah, **tidak** menyimpan array 1/3-oktaf, dan **tidak** menulis ringkasan 60 detik di varian ini.

---

## 1. Aturan Kontinuitas Sampel, Waktu, dan Validitas

1. **Batas Interval Terikat Indeks Sampel**:
   - Laju cuplik nominal $F_s = 48.000\text{ Hz}$.
   - 1 blok internal = **`6.000` sampel** (`125 ms`).
   - 1 rekaman reguler = **`80` blok = `480.000` sampel** (`10,000 s` nominal).
   - Batas interval dikendalikan oleh penghitung sampel aktual (`sample_index`), **bukan** `delay()`, tick UI, atau jam dinding yang bisa melompat.
2. **Waktu Monoton vs UTC**:
   - Akuisisi selalu memakai jam monotonik (`esp_timer_get_time()` / mikrosekon sejak boot).
   - Pemetaan ke **UTC** hanya aktif apabila sumber waktu tervalidasi (`NTP` atau `RTC/GNSS` dengan epoch $\ge 1.700.000.000$).
   - Saat belum sinkron, `time_src = UPTIME_S` dan nilai waktu adalah detik monoton sejak boot (`utc_start_iso` kosong di CSV; **tidak pernah menulis UTC palsu**).
   - Lompatan jam NTP/RTC atau restart **tidak** boleh memicu `record_id` duplikat (dijamin oleh `record_id` 64-bit monoton persisten di NVS + `boot_id` 32-bit monoton) maupun menggeser panjang interval yang sedang berjalan.
3. **Warm-up, Interval Parsial, Gap/Overrun, dan Sentinel**:
   - Blok awal setelah boot saat DC/HPF belum stabil (`< 2,0 s` / 16 blok pertama) ditandai `FLAG_WARMUP` (`bit 2`) dan **tidak** dipalsukan sebagai data normal.
   - Jika interval terhenti sebelum `480.000` sampel (misal shutdown terkontrol, gap DMA, atau overrun), rekaman tetap ditulis dengan `sample_count` aktual dan `FLAG_PARTIAL` (`bit 1`) / `FLAG_GAP_OVERRUN` (`bit 4`). **Dilarang keras melakukan zero-fill atau menahan nilai dari interval lama.**
   - Jika `sample_count == 0`, status = `INVALID` dan nilai level diisi sentinel.

---

## 2. Format Biner Penyimpanan Kompak (`SNM1` — Explicit Serialization)

Untuk mencapai retensi **62 hari (535.680 rekaman @ 10 s)** di LittleFS `9,875 MiB` **tanpa mengubah partisi** maupun mengorbankan identitas sesi/kalibrasi, penyimpanan dibagi menjadi **Chunk Ber-Header & Ber-CRC32**:

- **1 Chunk = 60 rekaman reguler** (= 10 menit pengukuran, atau `< 60` saat flush parsial/restart).
- **Ukuran tepat 1 Chunk penuh**: `40 B` (Header) + `60 × 14 B` (`840 B` Payload) + `4 B` (CRC32 IEEE 802.3) = **`884 B`** (`14,733 B/rekaman` efektif).

### 2.1 Header Chunk (`40 byte`, Little-Endian, Explicit Byte Offsets)

| Offset | Ukuran | Tipe | Field | Deskripsi & Satuan |
| :---: | :---: | :--- | :--- | :--- |
| `0` | 4 B | `char[4]` | `magic` | `"SNM1"` (`0x53 0x4E 0x4D 0x31`) |
| `4` | 1 B | `uint8` | `format_version` | `1` |
| `5` | 1 B | `uint8` | `record_count` | Jumlah rekaman dalam chunk (`1..60`) |
| `6` | 1 B | `uint8` | `mic_profile_id` | `0=MIC-0M`, `1=MIC-1M`, `2=MIC-10M` |
| `7` | 1 B | `uint8` | `cal_profile_id` | `0=NOMINAL_INMP441`, `1=USER_1KHZ_94DB`, `2=USER_OFFSET`, `3=LAB_SLM_REF` |
| `8` | 4 B | `uint32` | `node_id_hash` | Hash CRC32 stabil dari ID node (e.g. `sonometri-esp32s3-01`) |
| `12` | 4 B | `uint32` | `boot_session_id` | Nomor sesi/boot monotonik persisten di NVS (`1, 2, 3, ...`) |
| `16` | 8 B | `uint64` | `first_record_id` | ID rekaman global unik & monoton untuk rekaman ke-0 di chunk (`rec[i].id = first_record_id + i`) |
| `24` | 4 B | `uint32` | `base_utc_s` | Epoch UTC (detik) referensi chunk (`0` jika belum sinkron UTC) |
| `28` | 4 B | `uint32` | `base_mono_s` | Detik monotonik boot saat chunk dimulai |
| `32` | 2 B | `int16` | `cal_offset_cdb` | Offset kalibrasi pengguna dalam centi-dB (`offset_db * 100`, e.g. `-125` = `-1,25 dB`) |
| `34` | 2 B | `int16` | `mic_sens_cdb` | Sensitivitas nominal mikrofon pada 94 dB SPL dalam centi-dBFS (`-2600` = `-26,00 dBFS`) |
| `36` | 1 B | `uint8` | `chunk_flags` | `bit0=utc_anchored`, `bit1=camera_active`, `bit2=wifi_active`, `bit3=sd_active`, `bit4=partial_chunk_flush` |
| `37` | 3 B | `uint8[3]` | `reserved` | `0x00, 0x00, 0x00` (wajib 0 pada v1) |

### 2.2 Payload Rekaman Reguler (`14 byte` / Rekaman, Little-Endian, Explicit Byte Offsets)

| Offset | Ukuran | Tipe | Field | Skala / Satuan | Sentinel & Rentang Valid |
| :---: | :---: | :--- | :--- | :--- | :--- |
| `0` | 4 B | `uint32` | `interval_start_s` | Detik UTC (bila `FLAG_UTC_VALID=1`) atau detik monotonik sejak boot (`FLAG_UTC_VALID=0`) | `0..4.294.967.295` (UTC aman hingga tahun 2106) |
| `4` | 2 B | `int16` | `laeq_10s_cdb` | `0,01 dBA` (`round(LAeq * 100)`) | Sentinel **`-32768` (`0x8000`) = `INVALID/EMPTY`**; rentang ukur `-20,00..150,00 dBA` (`-2000..15000`) |
| `6` | 2 B | `int16` | `lzeq_10s_cdb` | `0,01 dBZ` (`round(LZeq * 100)`) | Sentinel **`-32768` (`0x8000`) = `INVALID/EMPTY`**; rentang ukur `-20,00..150,00 dBZ` (`-2000..15000`) |
| `8` | 2 B | `uint16` | `dom_hz` | `1 Hz` (`round(f_dom)`) | Sentinel **`65535` (`0xFFFF`) = `UNKNOWN/EMPTY`** (dilarang memakai `0 Hz` sebagai hasil ukur!); rentang valid `20..20000 Hz` |
| `10` | 3 B | `uint24` | `sample_count` | Jumlah sampel aktual (`LE 24-bit`: `b0 \| (b1<<8) \| (b2<<16)`) | Ideal 10 s = **`480.000`** (`0x075300`); rentang `0..16.777.215` |
| `13` | 1 B | `uint8` | `flags` | Bitmask status kualitas | Lihat tabel bitmask §2.3 |

### 2.3 Bitmask `flags` (`uint8`) & Status Kualitas

| Bit | Mask | Nama | Arti |
| :---: | :---: | :--- | :--- |
| 0 | `0x01` | `FLAG_VALID` | Rekaman valid secara akustik (`sample_count > 0` dan `laeq/lzeq` bukan sentinel) |
| 1 | `0x02` | `FLAG_PARTIAL` | Interval parsial (`sample_count != 480.000`, misal saat restart/stop/gap) |
| 2 | `0x04` | `FLAG_WARMUP` | Mengandung blok warm-up awal pasca-boot (transient DC/HPF) |
| 3 | `0x08` | `FLAG_CLIPPING` | Terdeteksi clipping ADC/I²S (`|s[n]| >= 8.388.000`) minimal 1 sampel |
| 4 | `0x10` | `FLAG_GAP_OVERRUN` | Terdeteksi gap/overrun I²S DMA atau jeda blok selama interval |
| 5 | `0x20` | `FLAG_UTC_VALID` | `interval_start_s` adalah epoch UTC tervalidasi (`1`), bukan uptime (`0`) |
| 6 | `0x40` | `FLAG_DOM_VALID` | Puncak frekuensi dominan memenuhi syarat *peak quality* (`dom_hz != 0xFFFF`) |
| 7 | `0x80` | `FLAG_SD_SYNCED` | Penanda status salinan microSD (hanya metadata runtime/status) |

- **Trailer Chunk (`4 byte`, offset `40 + record_count * 14`)**: `crc32_ieee` (`uint32` LE) dihitung atas seluruh byte header + payload (`0 .. 40 + record_count*14 - 1`).
- **Pembulatan**: `LAeq,10s` dan `LZeq,10s` dibulatkan *round-half-away-from-zero* ke `0,01 dB` (galat kuantisasi maks `±0,005 dB`). `dom_hz` dibulatkan ke `1 Hz` (`±0,5 Hz`, jauh lebih halus dari grid FFT `11,71875 Hz/bin`).

---

## 3. Format Ekspor Publik CSV (Siap Impor Spreadsheet / Excel)

Saat diekspor lewat HTTP (`/api/export/10s.csv`) atau disalin ke microSD (`/sonometri/export_10s.csv`), metadata sesi dari Header Chunk direkonstruksi penuh ke setiap baris RFC 4180 UTF-8:

```text
node_id,boot_session_id,record_id,mic_profile,cal_profile,cal_offset_db,interval_start_utc,interval_start_wib,interval_start_uptime_s,effective_duration_s,time_source,sample_count,laeq_10s_dba,lzeq_10s_dbz,dom_hz,quality_status,flags_hex,clipping,gap_overrun,warmup
```

**Aturan Representasi CSV**:
- `interval_start_utc` dan `interval_start_wib` **kosong (`""`)** saat `time_source = UPTIME_S` (tidak pernah mengisi UTC palsu).
- `dom_hz` bernilai **`UNKNOWN`** (atau kosong sesuai opsi, default `UNKNOWN` agar eksplisit di spreadsheet) saat `FLAG_DOM_VALID = 0` (`0xFFFF`). **Tidak pernah `0` atau `0.0`!**
- `laeq_10s_dba` dan `lzeq_10s_dbz` bernilai kosong saat `quality_status = INVALID` (`-32768`).
- `quality_status` bernilai salah satu dari: `VALID`, `PARTIAL`, atau `INVALID`.
- **Contoh CSV sintetis berlabel** tersedia di:
  - [`examples/sonometri_10s_synthetic_example.csv`](examples/sonometri_10s_synthetic_example.csv)
  - [`examples/sonometri_trace_125ms_synthetic_example.csv`](examples/sonometri_trace_125ms_synthetic_example.csv)

---

## 4. Kontrak Trace Diagnostik `125 ms` (Terbatas, Bukan Histori 62 Hari)

- **Fungsi**: Diagnostik jangka pendek (verifikasi timing blok, transient clipping, gap DMA, dan perubahan nada cepat) — **bukan** penyimpanan 62 hari, **tidak** menyimpan audio PCM mentah, dan **tidak** menyimpan array 1/3-oktaf.
- **Buffer RAM Ring**: `240` blok × `125 ms` = **30 detik terakhir** (`240 × 32 B = 7.680 B` di RAM/PSRAM), dapat diekspor via `/api/trace/125ms.csv` atau dump SD diagnostik berbatas durasi (maks 10 menit per sesi diagnostik eksplisit).
- **Kolom CSV Trace `125 ms`**:
  `boot_session_id,block_index,mono_start_ms,sample_count,energy_a_pa2_sum,energy_z_pa2_sum,laeq_125ms_dba,lzeq_125ms_dbz,laf_125ms_dba,dom_status,dom_block_hz,clipping,gap_overrun,warmup`
- **Pembedaan Wajib**: `laeq_125ms_dba` adalah rata-rata energi linier murni atas 6.000 sampel blok (`10 log10[(Σ p_A² / N)/p₀²]`), sedangkan `laf_125ms_dba` adalah keluaran detektor pembobotan waktu eksponensial Fast ($\tau = 125\text{ ms}$) pada akhir blok.
