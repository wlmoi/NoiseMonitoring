#!/usr/bin/env python3
"""
SONOMETRI V1 — Complete 8-Diagram Editorial Suite Generator.

Generates from a single canonical specification (guaranteeing 0% label drift):
  1. SONOMETRI/docs/diagrams/SONOMETRI.drawio   (8-page editable draw.io XML)
  2. SONOMETRI/docs/diagrams/01..08_*.svg       (1600x900 editorial vector SVGs)
  3. SONOMETRI/docs/diagrams/01..08_*.html      (standalone offline HTML, ZERO CDN)
  4. SONOMETRI/docs/diagrams/index.html         (offline diagram hub)
  5. SONOMETRI/docs/diagrams/01..08_*.png       (1600x900 crisp PNG exports)

Palette strictly follows TA specification:
  - pink   : Batas fisik node / casing
  - orange : Akuisisi (INMP441, I2S/DMA, mikrofon)
  - yellow : Pengolahan & penyimpanan lokal (DSP, LittleFS, microSD, NVS)
  - green  : Komunikasi (Wi-Fi lokal, Web UI, AUX I2C, GNSS)
  - purple : Daya & kondisi fisik (5V/3.3V, gasket, vent, IP54)
  - blue   : Sistem pusat opsional (bukan jalur wajib)
  - gray   : Pengguna (HP / Laptop di luar node)
"""

from __future__ import annotations

import html
import os
import subprocess
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple

W, H = 1600, 900

PALETTE: Dict[str, Tuple[str, str, str]] = {
    # name -> (fill, stroke, text)
    "pink":   ("#FCE7F3", "#BE185D", "#831843"),
    "orange": ("#FFEDD5", "#C2410C", "#7C2D12"),
    "yellow": ("#FEF9C3", "#A16207", "#713F12"),
    "green":  ("#DCFCE7", "#15803D", "#14532D"),
    "purple": ("#F3E8FF", "#7E22CE", "#581C87"),
    "blue":   ("#DBEAFE", "#1D4ED8", "#1E3A8A"),
    "gray":   ("#F1F5F9", "#475569", "#0F172A"),
    "white":  ("#FFFFFF", "#334155", "#0F172A"),
    "red":    ("#FEE2E2", "#B91C1C", "#7F1D1D"),
}


@dataclass
class Box:
    id: str
    x: int
    y: int
    w: int
    h: int
    title: str
    subtitle: str = ""
    color: str = "white"
    shape: str = "rect"       # rect | group | oval | diamond | io | note
    dashed: bool = False
    badge: str = ""           # e.g. AKTIF | OPSIONAL | PROVISIONAL | BELUM DIUJI | LULUS


@dataclass
class Edge:
    src: str
    dst: str
    label: str = ""
    dashed: bool = False
    color: str = "#334155"
    # Optional explicit polyline waypoints (x,y) for crisp non-overlapping orthogonal routing
    pts: List[Tuple[int, int]] = field(default_factory=list)


@dataclass
class DiagramSpec:
    slug: str
    page_name: str
    title: str
    takeaway: str
    boxes: List[Box]
    edges: List[Edge]
    legend_note: str = "Garis solid = jalur aktif wajib | Garis putus-putus = opsional / provisional / pemulihan"


def make_diagrams() -> List[DiagramSpec]:
    diagrams: List[DiagramSpec] = []

    # =========================================================================
    # DIAGRAM 1: Block Diagram Penggunaan ESP32-S3 (Wajib, Utama)
    # =========================================================================
    d1 = DiagramSpec(
        slug="01_block_esp32s3",
        page_name="01_Block_ESP32S3",
        title="01. Block Diagram Arsitektur Node SONOMETRI (ESP32-S3 WROOM N16R8 CAM)",
        takeaway="Satu ESP32-S3 menjalankan akuisisi INMP441, DSP 125 ms ke 10 s, dan simpan lokal 62 hari tanpa prasyarat server; microSD di luar chip, HP di luar casing.",
        boxes=[
            # Physical casing boundary (Pink)
            Box("casing", 30, 110, 1180, 695, "BATAS FISIK NODE / CASING SONOMETRI (Target IP54)", "", "pink", "group", False, "TARGET IP54"),
            # Inside casing: ESP32-S3 chip boundary
            Box("esp32", 265, 165, 650, 455, "ESP32-S3 WROOM N16R8 (16 MiB Flash, 8 MiB OPI PSRAM)", "Dual-Core FreeRTOS: Core 0 Audio/DSP | Core 1 Storage/Web/OLED", "white", "group", False, "AKTIF"),
            # Power inside casing
            Box("pwr", 55, 655, 225, 120, "Catu Daya Node", "Powerbank / 5V USB -> LDO 3.3V\nCommon GND + Decoupling", "purple", "rect", False, "AKTIF"),
            # Acquisition outside chip, inside casing
            Box("mic", 55, 210, 175, 120, "INMP441 MEMS", "MIC-0M (internal) /\nMIC-1M/10M (head)\nFs=48 kHz, 24-bit", "orange", "rect", False, "AKTIF"),
            Box("cam", 55, 390, 175, 115, "Kamera OV5640", "DVP 8-bit + SCCB\nGPIO 4..18\nDipertahankan V7", "orange", "rect", True, "PROVISIONAL"),
            # Core 0 blocks inside ESP32-S3
            Box("i2s", 290, 215, 180, 105, "ACQ-001: I2S0 / DMA", "Core 0: Baca DMA I2S\n48 kHz stereo\nSCK=40 / 42*", "orange", "rect", False, "AKTIF"),
            Box("dsp", 495, 215, 195, 105, "DSP-004: Engine 10 s", "Core 0: 125 ms (6000) ->\n80 blok (480k sampel)\nLAeq, LZeq, dom_hz", "yellow", "rect", False, "AKTIF"),
            Box("q10", 715, 215, 180, 105, "STO-001: Antrean 10 s", "FreeRTOS Queue 32\nTanpa blok audio\nNo raw PCM/octave", "yellow", "rect", False, "AKTIF"),
            # Core 1 storage & camera inside ESP32-S3
            Box("lfs", 715, 365, 180, 115, "STO-003: LittleFS 62d", "Core 1: SNM1 14 B/rec\n7.53 MiB / 8.68 MiB\nCRC32 + No Autoformat", "yellow", "rect", False, "AKTIF"),
            Box("psram", 290, 390, 180, 105, "Cam DVP + PSRAM", "8 MiB OPI PSRAM\nBuffer JPEG QVGA\nOn-demand snapshot", "yellow", "rect", True, "PROVISIONAL"),
            Box("web", 500, 390, 185, 105, "UI-002: Web Lokal", "Core 1: Wi-Fi SoftAP/STA\nDashboard offline + CSV\n10 s & trace 125 ms", "green", "rect", False, "AKTIF"),
            Box("nvs", 500, 515, 395, 80, "BOOT-002: NVS Monotonik & Profil", "boot_session_id, record_id, sd_sync_id, MIC-0M/1M/10M, kalibrasi", "yellow", "rect", False, "AKTIF"),
            # Outside ESP32-S3 chip, inside casing: microSD, AUX I2C, GNSS
            Box("sd", 965, 355, 215, 130, "microSDHC 32 GB FAT32", "Slot Onboard (LUAR CHIP!)\nSDMMC 1-bit: 39/38/40\nSalinan asinkron dedup", "yellow", "rect", True, "PROVISIONAL"),
            Box("aux", 315, 655, 260, 120, "AUX I2C (GPIO47/21)", "UI-001: OLED 1.3\" SH1106\nOpsional: INA219 (0x40)\n& RTC DS3231 (0x68)", "green", "rect", False, "AKTIF / OPT"),
            Box("gnss", 610, 655, 240, 120, "GNSS UART1 (GPIO14/2)", "Opsional sinkron UTC\n& koordinat lokasi\nDefault nonaktif", "green", "rect", True, "OPSIONAL"),
            # Outside casing: Phone/Laptop (Gray) & Optional Central Server (Blue)
            Box("user", 1265, 225, 295, 175, "HP / Laptop Pengguna", "Di LUAR Node (Tanpa Internet)\nKonfigurasi profil, cek status,\nunduh CSV 10 s & trace 125 ms", "gray", "rect", False, "LUAR NODE"),
            Box("srv", 1265, 470, 295, 155, "Server / Cloud Pusat", "BUKAN PRASYARAT UKUR!\nHanya opsional bila jaringan\ntersedia di kemudian hari", "blue", "rect", True, "OPSIONAL"),
        ],
        edges=[
            Edge("mic", "i2s", "I2S 48 kHz"),
            Edge("i2s", "dsp", "PCM24"),
            Edge("dsp", "q10", "Rec 10 s"),
            Edge("q10", "lfs", "Chunk 60 rec"),
            Edge("lfs", "sd", "SDMMC 1-bit (STO-004)", True, "#A16207"),
            Edge("cam", "psram", "DVP 8-bit", True, "#C2410C"),
            Edge("psram", "web", "JPEG", True, "#15803D"),
            Edge("lfs", "web", "CSV stream", False, "#15803D"),
            Edge("web", "user", "Wi-Fi Lokal", False, "#15803D", [(592, 390), (592, 342), (1232, 342), (1232, 300), (1265, 300)]),
            Edge("web", "srv", "Opsional", True, "#1D4ED8", [(592, 495), (592, 506), (1232, 506), (1232, 548), (1265, 548)]),
            Edge("esp32", "aux", "I2C 400kHz", False, "#15803D"),
            Edge("gnss", "esp32", "NMEA UTC", True, "#15803D"),
            Edge("pwr", "esp32", "5V -> 3.3V", False, "#7E22CE"),
        ],
    )
    diagrams.append(d1)

    # =========================================================================
    # DIAGRAM 2: Flowchart End-to-End Kode (3 Swimlanes + All 25 Verbatim FLOW IDs)
    # =========================================================================
    d2 = DiagramSpec(
        slug="02_flowchart_e2e",
        page_name="02_Flowchart_E2E",
        title="02. Flowchart End-to-End Firmware SONOMETRI_V1 (3 Swimlane & Semua ID Jejak Kode)",
        takeaway="Setiap blok pada tiga swimlane terhubung verbatim ke komentar // FLOW[ID] di kode sumber dan diuji otomatis oleh check_flow_trace.py.",
        boxes=[
            # 3 Swimlanes
            Box("lane_boot", 25, 105, 485, 715, "SWIMLANE 1: Boot & Konfigurasi (setup)", "", "purple", "group", False),
            Box("lane_acq",  530, 105, 510, 715, "SWIMLANE 2: Akuisisi & DSP (Core 0 Real-Time)", "", "orange", "group", False),
            Box("lane_sto",  1060, 105, 515, 715, "SWIMLANE 3: Penulis, Recovery & UI (Core 1)", "", "yellow", "group", False),

            # Lane 1: Boot
            Box("start", 170, 145, 195, 48, "Mulai (Power-On / Reset)", "", "gray", "oval"),
            Box("b1", 45, 215, 445, 62, "BOOT-001: Inisialisasi hardware dan validasi pin", "static_assert konflik GPIO40/42, flash, PSRAM", "purple", "rect"),
            Box("b2", 45, 298, 445, 62, "BOOT-002: Muat profil kalibrasi dan sesi NVS", "boot_session_id++, record_id monotonik, MIC/CAL", "yellow", "rect"),
            Box("b3", 45, 381, 445, 62, "BOOT-003: Mount LittleFS tanpa autoformat", "formatOnFail=false -> lindungi data eksisting", "yellow", "rect"),
            Box("b4", 45, 464, 445, 62, "BOOT-004: Inisialisasi I2S 48 kHz dan kamera OV5640", "I2S0 stereo + OV5640 opsional + SoftAP lokal", "orange", "rect"),
            Box("ui1", 45, 540, 445, 56, "UI-001: Perbarui OLED dan status kesehatan storage lokal", "SH1106 250 ms: LA10, LZ10, DOM, SEHAT/TERTUNDA/GAGAL", "green", "rect"),
            Box("ui2", 45, 610, 445, 56, "UI-002: Ekspor CSV 10 s dan trace 125 ms via Web lokal", "HTTP lokal tanpa internet (/api/export/10s.csv)", "green", "rect"),
            Box("ui3", 45, 680, 445, 56, "UI-003: Flush aman buffer parsial sebelum berhenti", "Serial FLUSH/STOP atau POST /api/flush", "purple", "rect"),
            Box("stop", 170, 755, 195, 48, "Selesai Aman", "", "gray", "oval"),

            # Lane 2: Core 0 Audio & DSP
            Box("a1", 550, 145, 470, 56, "ACQ-001: Baca DMA I2S stereo dan pilih kanal aktif", "480 frame/10 ms; zero alloc & zero flash I/O", "orange", "io"),
            Box("a3", 550, 218, 470, 54, "ACQ-003: Deteksi gap atau overrun akuisisi", "Tandai kFlagGapOverrun bila timeout / >25 ms", "red", "rect", True),
            Box("d1", 550, 289, 470, 54, "DSP-001: Unpack PCM24 dan normalisasi skala penuh", "s[n]=r[n]>>8; x[n]=s[n]/2^23; cek clipping", "yellow", "rect"),
            Box("d2", 550, 360, 470, 54, "DSP-002: Koreksi DC, HPF 14 Hz, K_cal, dan bobot A/Z", "EMA DC + HPF14 2-SOS + p_z(Pa) + A 4-SOS", "yellow", "rect"),
            Box("a2", 550, 431, 470, 54, "ACQ-002: Bentuk blok audio 125 ms (6000 sampel)", "Terkunci indeks sampel (bukan delay UI)", "orange", "rect"),
            Box("d3", 550, 502, 470, 54, "DSP-003: Hitung energi blok 125 ms dan simpan trace RAM", "Ring RAM 240 blok (30 s) + FFT 4096 ke PSD", "yellow", "rect"),
            Box("dec80", 660, 572, 250, 62, "Cukup 80 blok?", "Ya / Tidak", "white", "diamond"),
            Box("d4", 550, 650, 470, 50, "DSP-004: Gabungkan energi 80 blok untuk interval 10 detik", "LAeq,10s & LZeq,10s dari jumlah Pa^2 / N", "yellow", "rect"),
            Box("d5", 550, 712, 470, 46, "DSP-005: Agregasi spektrum FFT 4096 dan uji puncak dominan", "UNKNOWN (0xFFFF) bila broadband/flat", "yellow", "rect"),
            Box("d6", 550, 768, 470, 44, "DSP-006: Validasi interval penuh, parsial, atau tidak valid", "Tanpa zero-fill; tandai PARTIAL/WARMUP/CLIP", "yellow", "rect"),

            # Lane 3: Core 1 Storage & Recovery
            Box("s1", 1080, 145, 475, 56, "STO-001: Bentuk rekaman reguler 10 s dan enqueue ke penulis", "Queue non-blocking 32 rekaman", "yellow", "rect"),
            Box("e1", 1080, 218, 475, 54, "ERR-001: Tandai overflow saat antrean penuh tanpa blok audio", "Status OVERFLOW; task audio tetap lanjut", "red", "rect", True),
            Box("s2", 1080, 289, 475, 54, "STO-002: Serialisasi eksplisit payload 14 B dan header SNM1", "Little-endian 40 B hdr + 60x14 B + 4 B CRC32", "yellow", "rect"),
            Box("s3", 1080, 360, 475, 54, "STO-003: Tulis chunk LittleFS dengan CRC32 dan rotasi 62 hari", "Slot tetap 884 B x 8.928 slot (7.53 MiB)", "yellow", "rect"),
            Box("s5", 1080, 431, 475, 54, "STO-005: Verifikasi baca-balik CRC32 sebelum tandai tersimpan", "Baca ulang slot & cocokkan CRC32", "yellow", "rect"),
            Box("decsd", 1190, 502, 255, 62, "microSD siap?", "Ya / Tidak", "white", "diamond"),
            Box("s4", 1080, 580, 475, 52, "STO-004: Salin asinkron deduplicated ke microSD FAT32", "Cek record_id > sd_synced_id sebelum append", "yellow", "rect", True),
            Box("s6", 1080, 646, 475, 50, "STO-006: Tandai salinan microSD tersimpan pada kursor NVS", "Simpan sd_sync_id & sd_slot setelah CRC OK", "green", "rect", True),
            Box("e2", 1080, 710, 475, 46, "ERR-002: Pertahankan rekaman LittleFS saat microSD gagal atau penuh", "Health=TERTUNDA/GAGAL; data LFS utuh", "red", "rect", True),
            Box("e3", 1080, 768, 475, 44, "ERR-003: Jalankan retry dan backfill saat microSD pulih", "Backoff 5 s; salin tertunda secara dedup", "red", "rect", True),
        ],
        edges=[
            Edge("start", "b1"), Edge("b1", "b2"), Edge("b2", "b3"), Edge("b3", "b4"),
            Edge("b4", "a1", "Core 0", False, "#334155", [(490, 495), (518, 495), (518, 173), (558, 173)]),
            Edge("a1", "a3"), Edge("a3", "d1"), Edge("d1", "d2"), Edge("d2", "a2"), Edge("a2", "d3"),
            Edge("d3", "dec80"),
            Edge("dec80", "d4", "Ya"),
            Edge("d4", "d5"), Edge("d5", "d6"),
            Edge("d6", "s1", "Enqueue", False, "#334155", [(1020, 790), (1048, 790), (1048, 173), (1080, 173)]),
            Edge("s1", "e1", "Penuh", True, "#B91C1C"),
            Edge("s1", "s2", "OK", False, "#334155", [(1555, 173), (1568, 173), (1568, 316), (1555, 316)]),
            Edge("s2", "s3"), Edge("s3", "s5"), Edge("s5", "decsd"),
            Edge("decsd", "s4", "Ya", True, "#15803D"),
            Edge("s4", "s6", "CRC OK", True, "#15803D"),
            Edge("decsd", "e2", "Tidak", True, "#B91C1C", [(1445, 533), (1568, 533), (1568, 733), (1555, 733)]),
            Edge("e2", "e3", "Retry 5s", True, "#B91C1C"),
            Edge("b4", "ui1"), Edge("ui1", "ui2"), Edge("ui2", "ui3"), Edge("ui3", "stop"),
        ],
    )
    diagrams.append(d2)

    # =========================================================================
    # DIAGRAM 3: Diagram DSP (Simbol, Satuan & Cabang FFT; Tanpa Octave Logging)
    # =========================================================================
    d3 = DiagramSpec(
        slug="03_dsp_pipeline",
        page_name="03_DSP_Pipeline",
        title="03. Pipeline Pemrosesan Sinyal Akustik (DSP) 48 kHz — Simbol, Satuan & Cabang FFT",
        takeaway="Energi A dan Z diakumulasi dalam domain tekanan kuadrat (Pa^2) dari 80 blok 125 ms ke 10 s; frekuensi dominan dipilih dari PSD 4096-pt teragregasi tanpa menyimpan pita 1/3 oktaf.",
        boxes=[
            Box("n0", 35, 165, 190, 120, "Input I2S0 Stereo", "r[n] (int32 word)\nFs = 48.000 Hz\nKanal aktif: Left", "orange", "io", False, "AKTIF"),
            Box("n1", 265, 165, 220, 120, "Unpack & Norm (DSP-001)", "s[n] = r[n] >> 8 (PCM24)\nx[n] = s[n] / 2^23 (FS)\nCek |s[n]| >= 8.388.000", "orange", "rect", False, "AKTIF"),
            Box("n2", 525, 165, 235, 120, "DC & HPF14 (DSP-002)", "d[n]: EMA alpha=0.0005\nx_h[n] = HPF14{x[n]-d[n]}\n2-SOS Butterworth 14 Hz", "yellow", "rect", False, "AKTIF"),
            Box("n3", 800, 165, 225, 120, "Skala Kalibrasi Pa", "p_z[n] = K_cal * x_h[n]\nSatuan: Pascal (Pa)\nK_cal = K_nom * 10^(off/20)", "yellow", "rect", False, "AKTIF"),

            # Z-branch (top right)
            Box("nz", 1075, 130, 220, 100, "Energi Blok Z (125 ms)", "E_Z,b = Sum p_z[n]^2\nN_b = 6.000 sampel\n(Tanpa filter A/C)", "yellow", "rect", False, "AKTIF"),
            Box("nz10", 1335, 130, 230, 100, "LZeq,10s (dBZ)", "10*log10((Sum E_Z / N)/p0^2)\nN = 480.000 (80 blok)\np0 = 20 uPa", "green", "io", False, "DISIMPAN"),

            # A-branch (middle)
            Box("na_flt", 800, 345, 225, 110, "Filter A-Weight (IEC)", "p_A[n] = H_A{p_z[n]}\n4-SOS @ 48 kHz\nGalat maks 0.0043 dB", "yellow", "rect", False, "AKTIF"),
            Box("na", 1075, 345, 220, 110, "Energi Blok A (125 ms)", "E_A,b = Sum p_A[n]^2\nTerpisah dari LAF\n(tau=125 ms eksponensial)", "yellow", "rect", False, "AKTIF"),
            Box("na10", 1335, 345, 230, 110, "LAeq,10s (dBA)", "10*log10((Sum E_A / N)/p0^2)\nAgregasi energi Pa^2\nBUKAN rata-rata dB!", "green", "io", False, "DISIMPAN"),

            # FFT branch (bottom)
            Box("fft1", 265, 535, 250, 120, "Buffer & Window Hann", "4.096 sampel p_z[n]\ndf = 48000/4096 = 11.72 Hz\nZero-mean + w_Hann[n]", "yellow", "rect", False, "AKTIF"),
            Box("fft2", 560, 535, 260, 120, "FFT Radix-2 & PSD 10 s", "X[k] -> P_10s[k] = Avg|X[k]|^2\nAgregasi 80 frame FFT\n(DSP-005)", "yellow", "rect", False, "AKTIF"),
            Box("fft3", 865, 535, 260, 120, "Uji Prominence & Parabolik", "Cek Global >= 6 dB &\nLocal SNR >= 6 dB\nTolak white/pink noise!", "yellow", "rect", False, "AKTIF"),
            Box("dom", 1170, 535, 395, 120, "Frekuensi Dominan 10 s (Hz)", "Nada jelas -> dom_hz (uint16, 20..20000 Hz)\nBroadband/hening -> UNKNOWN (0xFFFF, BUKAN 0 Hz!)", "green", "io", False, "DISIMPAN"),

            # Explicit prohibition note
            Box("note_no_oct", 35, 705, 1530, 95, "BATAS KONTRAK DATA & TRACE DIAGNOSTIK", "1) Trace 125 ms hanya disimpan di Ring RAM terbatas (240 blok = 30 s) untuk diagnostik, BUKAN histori 62 hari.   2) Raw PCM audio & array 1/3 oktaf TIDAK PERNAH direkam ke storage persisten.", "pink", "note", False, "ATURAN WAJIB"),
        ],
        edges=[
            Edge("n0", "n1", "r[n] int32"),
            Edge("n1", "n2", "x[n] (FS)"),
            Edge("n2", "n3", "x_h[n]"),
            Edge("n3", "nz", "p_z[n] (Pa)"),
            Edge("nz", "nz10", "Sum 80 blok"),
            Edge("n3", "na_flt", "p_z[n] (Pa)"),
            Edge("na_flt", "na", "p_A[n] (Pa)"),
            Edge("na", "na10", "Sum 80 blok"),
            Edge("n3", "fft1", "p_z[n] (Pa)", False, "#A16207"),
            Edge("fft1", "fft2", "w[n]*p_z[n]"),
            Edge("fft2", "fft3", "PSD_10s[k]"),
            Edge("fft3", "dom", "dom_hz / 0xFFFF"),
        ],
    )
    diagrams.append(d3)

    # =========================================================================
    # DIAGRAM 4: Timing Diagram 48 kHz -> 125 ms -> 10 s -> Commit + Contoh Gap
    # =========================================================================
    d4 = DiagramSpec(
        slug="04_timing_48khz",
        page_name="04_Timing_48kHz",
        title="04. Timing Diagram Akuisisi 48 kHz, Batas Sampel, Antrean, Commit & Penanganan Gap",
        takeaway="Batas blok 125 ms dan rekaman 10 s dikunci ke kontinuitas indeks sampel (480.000 sampel), memisahkan waktu akuisisi, waktu antre, dan waktu commit persisten; gap ditandai PARTIAL tanpa zero-fill.",
        boxes=[
            Box("t1", 40, 125, 1520, 120, "LAPISAN 1 — WAKTU AKUISISI (Core 0, Terkunci Jam I2S 48.000 Hz = 20.833 us/sampel)", "DMA Read: 480 sampel stereo / 10 ms  |  Blok 125 ms = 6.000 sampel eksak (bukan delay()!)  |  Warm-up boot: 16 blok pertama (2.0 s) ditandai kFlagWarmup", "orange", "rect", False, "CORE 0"),
            Box("blk0", 55, 270, 260, 88, "Blok #0 (0..125 ms)", "Sampel 0..5.999\nE_A,0 & E_Z,0 + FFT #0", "orange", "rect"),
            Box("blk1", 340, 270, 260, 88, "Blok #1 (125..250 ms)", "Sampel 6.000..11.999\nE_A,1 & E_Z,1 + FFT #1", "orange", "rect"),
            Box("blkn", 625, 270, 290, 88, "... Blok #2 .. #79 ...", "Akumulasi energi Pa^2\nhingga 80 blok = 480.000", "orange", "rect"),
            Box("rec10", 955, 270, 280, 88, "Rekaman 10 s Terbentuk", "t_acq selesai @ 10.000 s\nrecord_id monotonik\nEnqueue (non-blocking)", "yellow", "rect", False, "t_antre"),
            Box("commit", 1275, 270, 285, 88, "Commit Persisten (SNM1)", "Batch 60 rekaman = 10 mnt\nTulis 884 B + Baca CRC32\n(atau flush parsial aman)", "green", "rect", False, "t_persist"),

            Box("t_clk", 40, 400, 745, 155, "ATURAN TIMESTAMP & LOMPATAN JAM (UTC vs Uptime Monotonik)", "- Saat belum sinkron NTP/RTC/GNSS: time_source=UPTIME_MONO, interval_start_s=uptime.\n- DILARANG menulis UTC palsu sebelum epoch >= 1.700.000.000 tervalidasi.\n- Saat jam sinkron / lompat: record_id tetap naik +1 (NVS), batas 480k sampel tidak bergeser.", "purple", "rect", False, "ANTI DUPLIKAT"),
            Box("t_gap", 815, 400, 745, 155, "CONTOH KASUS GAP / OVERRUN AKUISISI (Tanpa Zero-Fill!)", "Skenario: DMA delay > 25 ms atau stop pada 3.500 s (N = 168.000 sampel, bukan 480.000).\nHasil kontrak rekaman:\n  sample_count = 168000 | effective_duration_s = 3.500 | flags |= PARTIAL (0x02) | GAP (0x10)\n  LAeq/LZeq dihitung dari 168.000 sampel aktual -> TIDAK di-zero-fill & TIDAK menahan nilai lama!", "red", "rect", True, "PARTIAL"),

            Box("t_10m", 40, 595, 1520, 200, "TARGET BENCHMARK 10 MENIT IDEAL @ 48 kHz (Skenario Uji Hardware §9.2)", "Durasi = 600 detik  =>  4.800 blok 125 ms  =>  60 rekaman reguler 10 s (1 chunk SNM1 penuh = 884 B)  =>  28.800.000 sampel.\nVerifikasi lintas media: cocokkan record_id, sample_count, time_source, LAeq,10s, LZeq,10s, dan dom_hz yang IDENTIK antara LittleFS, microSD, dan CSV ekspor Web.\nBatas kehilangan data daya putus mendadak (worst-case): maks 59 rekaman (9 mnt 50 dtk) di buffer RAM sebelum flush 10-menitan.", "yellow", "note", False, "TOLOK UKUR"),
        ],
        edges=[
            Edge("blk0", "blk1", "6000"),
            Edge("blk1", "blkn", "6000"),
            Edge("blkn", "rec10", "80 blok"),
            Edge("rec10", "commit", "Queue -> Flash"),
        ],
    )
    diagrams.append(d4)

    # =========================================================================
    # DIAGRAM 5: Wiring & 3 Profil Mikrofon (0 m / 1 m / 10 m) + Konflik GPIO40
    # =========================================================================
    d5 = DiagramSpec(
        slug="05_wiring_mic_modes",
        page_name="05_Wiring_Mic_Modes",
        title="05. Wiring Pinout, Penyelesaian Konflik GPIO40->GPIO42 & Profil Mikrofon (0 m / 1 m / 10 m)",
        takeaway="Satu kepala diferensial LVDS/RS-422 melayani 1 m dan 10 m tanpa ESP32 kedua; pin SCK dipindah ke GPIO42 hanya saat microSD 1-bit aktif (status PROVISIONAL, cek kontinuitas PCB dulu).",
        boxes=[
            # Top banner: GPIO40 conflict resolution
            Box("conf_a", 35, 115, 470, 145, "PROFIL A: Tanpa MicroSD (Baseline V7 Aktif)", "Build: -DSONOMETRI_ENABLE_SDMMC=0\nINMP441: SCK=GPIO40 | WS=GPIO41 | SD=GPIO1 (+100k)\nMicroSD slot: WAJIB KOSONG!", "green", "rect", False, "TERVERIFIKASI V7"),
            Box("conf_b", 565, 115, 515, 145, "PROFIL B: Dengan MicroSD Onboard (ESP-0100)", "Build: -DSONOMETRI_ENABLE_SDMMC=1\nPINDAH HANYA SCK -> GPIO42 | WS=41 | SD=1 | OV5640 tetap\nMicroSD 1-bit: CLK=GPIO39 | CMD=GPIO38 | D0=GPIO40", "yellow", "rect", True, "PROVISIONAL"),
            Box("conf_c", 1120, 115, 445, 145, "Syarat Wajib Sebelum Profil B & Baseboard", "1. Cek kontinuitas slot SD (daya MATI) ke 38/39/40.\n2. Cek GPIO42 bebas dari JTAG/pull eksternal.\n3. Cek 38-pin baseboard (5V/3V3/GND) daya MATI.\n4. JANGAN masukkan 5 V ke GPIO / INMP441!", "red", "rect", True, "WAJIB CEK PCB"),

            # Panel 1: MIC-0M
            Box("p0m", 35, 295, 470, 495, "PANEL 1 — MIC-0M (Internal, Single-Ended <= 10 cm)", "", "orange", "group", False, "AKTIF"),
            Box("p0_esp", 60, 355, 180, 150, "ESP32-S3 I2S0", "SCK (40 atau 42*)\nWS  (GPIO41)\nSD  (GPIO1)\n3.3V & GND", "yellow", "rect"),
            Box("p0_mic", 295, 355, 185, 150, "INMP441 Internal", "L/R -> GND (Left)\nVDD -> 3.3V + 10uF/100nF\nSD + 100k pull-down\nDi balik vent ePTFE", "orange", "rect"),
            Box("p0_note", 60, 540, 420, 220, "Karakteristik MIC-0M", "- Tanpa kabel eksternal & tanpa IC transceiver.\n- Cocok untuk uji baseline & casing kompak.\n- Wajib kalibrasi akustik dengan vent terpasang.\n- Label NVS sesi: MIC-0M.\n- Status: V7 jalan; SONOMETRI 10 s BELUM DIUJI.", "white", "note"),

            # Panel 2: MIC-1M
            Box("p1m", 535, 295, 505, 495, "PANEL 2 — MIC-1M (Head Eksternal 1 m, Diferensial)", "", "orange", "group", True, "BELUM DIUJI"),
            Box("p1_node", 560, 355, 200, 165, "Sisi Node (LVDS)", "TX: BCLK->Pair1\nTX: WS  ->Pair2\nRX: Pair3->SD (100R)\nKirim 5V+GND Pair4", "yellow", "rect", True),
            Box("p1_head", 820, 355, 195, 165, "Head Tunggal (1 m)", "RX: Pair1/2 (100R)\nINMP441 + 100k PD\nTX: SD->Pair3\nLDO 5V->3.3V lokal", "orange", "rect", True),
            Box("p1_note", 560, 550, 455, 210, "Batas Single-Ended <-> Diferensial (1 m)", "- Kabel STP Cat5e/6 (shield GND di sisi node saja).\n- Satu rancangan head identik untuk 1 m & 10 m.\n- Tidak ada ESP32/SBC kedua pada kepala mic.\n- Round-trip delay ~25 ns (margin sangat lega).\n- Status: Rancangan siap; hardware BELUM DIUJI.", "white", "note"),

            # Panel 3: MIC-10M
            Box("p10m", 1070, 295, 495, 495, "PANEL 3 — MIC-10M (Head Eksternal 10 m, Diferensial)", "", "purple", "group", True, "BELUM DIUJI"),
            Box("p10_node", 1095, 355, 200, 165, "Sisi Node (LVDS)", "SN65LVDS31 / 32\nBCLK 3.072 MHz out\nWS 48 kHz out\nSD return + 100R", "yellow", "rect", True),
            Box("p10_head", 1345, 355, 195, 165, "Head Sama (10 m)", "Cat6 STP low-skew\nTerminasi 100R 1%\nLDO 3.3V lokal\nINMP441 + ePTFE", "orange", "rect", True),
            Box("p10_note", 1095, 550, 445, 210, "Anggaran Timing 10 m (AN-1177 & UM11732)", "- T_BCLK = 325.5 ns | T_half = 162.8 ns.\n- Round-trip 10 m: tipikal 138 ns, worst-case 187 ns.\n- Jika skew > margin: pakai Cat6 NVP>=0.72 atau\n  atur inversi fase sampling setelah uji osiloskop.\n- Status: BELUM DIUJI (wajib pola bit + SLM acuan).", "red", "note", True),
        ],
        edges=[
            Edge("conf_a", "conf_b", "Aktifkan SD -> pindah SCK=42", True, "#A16207"),
            Edge("conf_b", "conf_c", "Verifikasi fisik", True, "#B91C1C"),
            Edge("p0_esp", "p0_mic", "BCLK/WS -> | <- SD"),
            Edge("p1_node", "p1_head", "STP 1m (3 diff + 5V)", True),
            Edge("p10_node", "p10_head", "STP 10m (3 diff + 5V)", True, "#7E22CE"),
        ],
    )
    diagrams.append(d5)

    # =========================================================================
    # DIAGRAM 6: Penyimpanan 62 Hari, Dedup MicroSD & Pemulihan
    # =========================================================================
    d6 = DiagramSpec(
        slug="06_storage_recovery",
        page_name="06_Storage_Recovery",
        title="06. Arsitektur Penyimpanan 62 Hari (Tanpa SD vs Dengan SD), CRC32 & Alur Pemulihan",
        takeaway="LittleFS (7.53 MiB / 8.68 MiB efektif) adalah sumber primer 62 hari yang terverifikasi CRC32; microSD 32 GB adalah salinan asinkron deduplicated tanpa panah ACK server pusat.",
        boxes=[
            # Top pipeline
            Box("st1", 35, 130, 225, 115, "1. Terukur (10 s)", "record_id monotonik\nLAeq, LZeq, dom_hz,\nsample_count, flags", "orange", "rect", False, "CORE 0"),
            Box("st2", 305, 130, 225, 115, "2. Antre RAM", "Queue 32 + Buffer 60 rec\n(maks 10 mnt sebelum flush)\nOverflow -> OVERFLOW", "yellow", "rect", False, "NON-BLOCK"),
            Box("st3", 575, 130, 285, 115, "3. Tersimpan Lokal (LittleFS)", "Format SNM1 v1 (884 B/chunk)\nBaca-balik CRC32 WAJIB OK\nRotasi ring 8.928 slot", "yellow", "rect", False, "SUMBER PRIMER"),
            Box("st4", 915, 130, 295, 115, "4. Disalin SD / Tertunda", "Salin asinkron ke FAT32\nDedup via sd_synced_id (NVS)\nSD gagal -> TERTUNDA/GAGAL", "yellow", "rect", True, "ASINKRON"),
            Box("st5", 1265, 130, 295, 115, "5. Ekspor Lokal Mandiri", "HP/Laptop via HTTP lokal\nCSV 10 s + header sesi\nZERO ACK server pusat!", "green", "io", False, "OFFLINE"),

            # Comparison Left: Tanpa SD
            Box("cmp_no", 35, 305, 745, 250, "MODE TANPA SD (Flash Internal ESP32-S3 — 16 MB Partisi app3M_fat9M_16MB)", "Partisi ffat bruto = 9.875 MiB (10.354.688 B)  |  Kapasitas efektif bersih = 8.676 MiB (9.097.216 B)\n- Payload teoritis 14 B x 535.680 rec       = 7.499.520 B (7.152 MiB)\n- File ring SNM1 aktual (884 B x 8.928)    = 7.892.352 B (7.527 MiB) -> MARGIN +1.149 MiB (71.35 hari!)\n- Pembanding 16 B/rec = 8.562 MiB (ketat)  |  Pembanding 96 B/rec = 49.051 MiB (GAGAL -40.37 MiB)\n- Lokasi CRC32: 4 byte terakhir tiap chunk (menutupi 40 B header + N x 14 B payload).", "yellow", "rect", False, "LULUS REPLAY"),

            # Comparison Right: Dengan SD
            Box("cmp_sd", 815, 305, 745, 250, "MODE DENGAN SD (MicroSDHC 32 GB FAT32 — Salinan Deduplicated)", "Kapasitas efektif FAT32 ~27.8 GiB -> 62 hari biner (7.53 MiB) + CSV (74.3 MiB) = 81.8 MiB (<0.3% kartu!)\n- LittleFS tetap menjadi sumber tulis primer agar audio kebal terhadap latency/lepasnya kartu SD.\n- Kursor NVS (sd_synced_id) memastikan rekaman yang sama tidak pernah terduplikasi saat retry.\n- SD dilepas / penuh / error tulis: LittleFS tetap menyimpan utuh, UI menampilkan TERTUNDA / GAGAL.\n- SD dipasang kembali: retry backoff 5 s menyalin otomatis seluruh chunk tertunda (teruji 800 fault).", "green", "rect", True, "PROVISIONAL HW"),

            # Failure & Recovery strip
            Box("recov", 35, 600, 1525, 195, "KEBIJAKAN KEAMANAN DATA & PEMULIHAN (Terbukti pada Replay 536.880 Rekaman)", "1. NO AUTO-FORMAT: LittleFS.begin(false) & SD_MMC.begin(..., false) -> data tidak pernah terhapus diam-diam saat mount error.\n2. RESTART & PARTIAL CHUNK: Flush aman (UI-003) menandai kChunkFlagPartialFlush; boot_session_id naik monotonik di NVS.\n3. DAYA PUTUS MENDADAK: Worst-case kehilangan buffer RAM belum flush = maks 59 rekaman (9 mnt 50 dtk); slot sebelumnya aman terverifikasi CRC32.\n4. BATAS KLAIM: Replay 536.880 rekaman LULUS di host; soak fisik 62 hari pada flash ESP32-S3 & microSD tetap berstatus BELUM DIUJI.", "pink", "note", False, "ZERO AUTOFORMAT"),
        ],
        edges=[
            Edge("st1", "st2", "Enqueue"),
            Edge("st2", "st3", "SNM1 + CRC32"),
            Edge("st3", "st4", "Backfill dedup", True),
            Edge("st3", "st5", "CSV lokal"),
            Edge("st4", "st5", "Salinan SD", True),
            Edge("st4", "recov", "Retry 5 s bila gagal", True, "#B91C1C"),
        ],
    )
    diagrams.append(d6)

    # =========================================================================
    # DIAGRAM 7: Diagram Casing, Exploded / Potongan & Jalur Daya (Target IP54)
    # =========================================================================
    d7 = DiagramSpec(
        slug="07_casing_power",
        page_name="07_Casing_Power",
        title="07. Potongan Mekanik Casing Bergasket, Jalur Daya & Titik Risiko Masuk Air/Debu (Target IP54)",
        takeaway="Opsi utama memakai box ABS/PC bergasket + tray 3D-print PETG; IP54 (IEC 60529) adalah target rakitan lengkap termasuk vent ePTFE, jendela kamera, dan cable gland—bukan rating yang sudah diperoleh.",
        boxes=[
            # Outer gasketed box
            Box("box_out", 40, 120, 960, 665, "BOX ABS/PC BERGASKET EPDM (Provisional ~158 x 90 x 60 mm — Non-Logam untuk RF 2.4 GHz)", "", "pink", "group", False, "TARGET IP54"),
            # Lid & Gasket
            Box("lid", 75, 170, 890, 68, "Tutup Box + Alur Gasket EPDM Pabrikan (Titik Risiko #1: kompresi baut penutup harus merata)", "", "purple", "rect", False, "CEK SEAL"),
            # Camera window
            Box("camw", 75, 265, 250, 115, "Jendela Kamera OV5640", "Akrilik bening 2 mm + sealant\nTitik Risiko #2: celah tepi lensa\n(Uji tisu kering tanpa daya)", "purple", "rect", True, "PROVISIONAL"),
            # MIC-0M Vent
            Box("vent", 355, 265, 285, 115, "Port Vent MIC-0M (ePTFE)", "sonometri_mic0m_vent_cap.stl\nBore 4 mm + membran hidrofobik\nTitik Risiko #3 + uji akustik!", "orange", "rect", True, "BELUM DIUJI"),
            # Antenna keep-out
            Box("ant", 670, 265, 295, 115, "Zona Antena Wi-Fi 2.4 GHz", "Keep-out >= 12 mm bebas logam\n& baterai agar SoftAP/STA stabil\nArahkan ujung PCB ke dinding atas", "green", "rect", False, "RF CLEAR"),

            # Internal 3D tray
            Box("tray", 75, 415, 890, 210, "INTERNAL TRAY CETAK 3D PETG/ASA (sonometri_internal_tray.stl — 142 x 76 x 14 mm)", "", "yellow", "group", False, "PROVISIONAL"),
            Box("pcb", 105, 470, 325, 130, "ESP32-S3 CAM + Standoff M3", "Akses bebas slot microSD & USB-C\nOLED 1.3\" terpisah di atas\nINMP441 + 100k pull-down", "yellow", "rect"),
            Box("bat", 465, 470, 260, 130, "Kompartemen Daya / Powerbank", "Dipisahkan dinding sekat 2.4 mm\nTali velcro pengunci + radius kabel\n5V USB -> 3.3V LDO + decoupling", "purple", "rect"),
            Box("sr", 755, 470, 185, 130, "Strain Relief Collar", "Klem kabel STP\nMIC-1M / MIC-10M\nAnti tarik solder", "orange", "rect", True),

            # Bottom cable glands
            Box("gl1", 130, 660, 340, 95, "Cable Gland PG7 (Daya 5 V Eksternal)", "Titik Risiko #4: diameter kabel harus pas\n3..6.5 mm + mur gasket rapat (posisi bawah!)", "purple", "rect", True, "RISIKO AIR"),
            Box("gl2", 545, 660, 370, 95, "Cable Gland PG9 (Kabel STP MIC-1M/10M)", "Titik Risiko #5: jalur keluar kepala mic\n+ head housing (sonometri_mic_head_housing.stl)", "orange", "rect", True, "BELUM DIUJI"),

            # Right panel: Power & Verification rules
            Box("pwr_blk", 1040, 120, 520, 305, "JALUR DAYA & ISOLASI NOISE", "1. Sumber: Powerbank 5V / Adaptor 5V USB / LiFePO4+Buck.\n2. Rel 3.3 V: Jaga >= 3.10 V saat Wi-Fi + OV5640 + SD aktif.\n3. Pemisahan fisik: Kompartemen baterai dipisah sekat dari\n   ESP32-S3 & jalur I2S untuk menekan gangguan EMI.\n4. Head MIC-1M/10M: kirim 5V via Pair 4 -> LDO 3.3V lokal\n   low-noise + 10 uF/100 nF tepat di VDD INMP441.\n5. JANGAN pernah menghubungkan 5 V ke GPIO atau INMP441.", "purple", "note", False, "KESELAMATAN"),
            Box("ip_blk", 1040, 460, 520, 325, "VERIFIKASI IP54 (IEC 60529) & BATAS KLAIM", "- STATUS SAAT INI: TARGET DESAIN (BELUM DIUJI).\n- Label IP65 box kosong / gland BUKAN bukti rating rakitan.\n- Urutan verifikasi mekanik yang aman:\n   a) Ukur PCB/box fisik -> finalisasi parameter STL.\n   b) Uji kebocoran mekanik HANYA dengan kertas tisu\n      kering (ELEKTRONIK DIKELUARKAN!).\n   c) Uji akustik vent ePTFE sebelum & sesudah pasang.\n- DILARANG uji cipratan air pada elektronik hidup!", "red", "note", True, "TARGET IP54"),
        ],
        edges=[
            Edge("gl1", "bat", "5V USB"),
            Edge("bat", "pcb", "5V -> 3.3V"),
            Edge("vent", "pcb", "MIC-0M", True),
            Edge("gl2", "sr", "STP 1m/10m", True),
            Edge("sr", "pcb", "LVDS", True),
            Edge("camw", "pcb", "OV5640", True),
        ],
    )
    diagrams.append(d7)

    # =========================================================================
    # DIAGRAM 8: Diagram Verifikasi & Pemasangan Bukti Lintas Sumber
    # =========================================================================
    d8 = DiagramSpec(
        slug="08_verification_matrix",
        page_name="08_Verification_Matrix",
        title="08. Arsitektur Verifikasi SONOMETRI: Sintetis, Storage 62 Hari, Akustik SLM & Traceability ID",
        takeaway="Verifikasi host sintetis (DSP C++/Python) dan replay storage 62 hari telah LULUS; uji board 10 menit, link 10 m, soak fisik, dan perbandingan SLM acuan tetap ditandai BELUM DIUJI.",
        boxes=[
            # Pillar 1: Synthetic DSP (PASSED)
            Box("v1", 35, 130, 480, 360, "PILAR 1 — STIMULUS SINTETIS (HOST)", "", "green", "group", False, "LULUS"),
            Box("v1_in", 60, 185, 430, 82, "Vektor Uji Deterministik (Seeded)", "Unpack +/-, DC, impuls, floor, clip, 1 Pa (93.98 dB),\n-6.02 dB, 5s 60+5s 70 (67.40), 1/2.5/5kHz, white/pink", "orange", "rect"),
            Box("v1_run", 60, 285, 430, 82, "Dua Eksekutor Independen", "1) Native C++17 (test_dsp_and_codec_cpp.cpp): 15/15 PASS\n2) Python/SciPy (dsp_reference_verify.py): 15/15 LULUS", "yellow", "rect"),
            Box("v1_ev", 60, 385, 430, 82, "Bukti Tersimpan (evidence/)", "cpp_host_unit_tests.txt\ndsp_host_test_results.csv & .json", "green", "io", False, "LULUS"),

            # Pillar 2: 62-Day Storage Replay (PASSED host, soak NOT tested)
            Box("v2", 560, 130, 480, 360, "PILAR 2 — REPLAY STORAGE 62 HARI (HOST)", "", "green", "group", False, "LULUS REPLAY"),
            Box("v2_in", 585, 185, 430, 82, "Skenario 536.880 Rekaman (8.951 Chunk)", "Wrap > 62 hari, 4 restart (partial chunk),\nlompatan jam UPTIME->UTC, 800 fault SD", "orange", "rect"),
            Box("v2_run", 585, 285, 430, 82, "Eksekutor Skema SNM1 Aktual", "storage_replay_62d.py + storage_budget_calc.py\nLFS 7.527 MiB (+1.149 MiB margin), 0 duplikat", "yellow", "rect"),
            Box("v2_ev", 585, 385, 430, 82, "Bukti Tersimpan (evidence/)", "storage_replay_62d_report.json & .csv\n(CATATAN: Soak fisik 62d = BELUM DIUJI)", "green", "io", False, "HOST LULUS"),

            # Pillar 3: Physical Board + Calibrated SLM (NOT YET TESTED)
            Box("v3", 1085, 130, 480, 360, "PILAR 3 — BOARD FISIK & SLM ACUAN", "", "red", "group", True, "BELUM DIUJI"),
            Box("v3_in", 1110, 185, 430, 82, "Uji Board 10 Menit & 3 Mode Mic", "4.800 blok / 60 rekaman / 28.800.000 sampel\nTanpa/dengan kamera+Wi-Fi+SD | 0 m, 1 m, 10 m", "orange", "rect", True),
            Box("v3_run", 1110, 285, 430, 82, "Konsistensi SLM Acuan Terkalibrasi", "Min 3 ulangan/titik PoC, jendela setara (LAeq,10s)\nPisahkan bias, repeatability, noise floor, drift", "purple", "rect", True),
            Box("v3_ev", 1110, 385, 430, 82, "Blocker Fisik & Batas Klaim", "Alat SLM acuan + board + kartu SD belum di-bench.\nDILARANG mengklaim hasil akustik / Class 1/2!", "red", "io", True, "BELUM DIUJI"),

            # Bottom cross-source ID pairing & flow trace check
            Box("pair", 35, 535, 1530, 260, "CARA MENEMUKAN PASANGAN REKAMAN YANG SAMA LINTAS MEDIA & AUDIT JEJAK KODE", "1. Kunci Primer Rekaman: pasangan (node_id, boot_session_id, record_id) yang monotonik di NVS -> memastikan rekaman ke-k di LittleFS (/snm1_ring.bin), salinan microSD (/sonometri/snm1_mirror.bin), tampilan OLED/Web, dan ekspor CSV (/api/export/10s.csv) menunjuk ke interval 480.000 sampel yang IDENTIK.\n2. Kompilasi Dual-Profil Firmware: build_sonometri.ps1 -> firmware_compile_no_sd.txt (LULUS) & firmware_compile_with_sd.txt (LULUS) di direktori build terpisah.\n3. Audit Jejak Diagram <-> Kode: check_flow_trace.py memeriksa 25 ID (BOOT/ACQ/DSP/STO/ERR/UI) antara SONOMETRI.drawio, kode C++, dan FLOW_TRACE.csv (0 duplikat, 0 yatim).", "blue", "note", False, "TRACEABILITY"),
        ],
        edges=[
            Edge("v1_in", "v1_run"), Edge("v1_run", "v1_ev"),
            Edge("v2_in", "v2_run"), Edge("v2_run", "v2_ev"),
            Edge("v3_in", "v3_run", "", True, "#B91C1C"), Edge("v3_run", "v3_ev", "", True, "#B91C1C"),
            Edge("v1_ev", "pair"), Edge("v2_ev", "pair"), Edge("v3_ev", "pair", "Menunggu bench", True, "#B91C1C"),
        ],
    )
    diagrams.append(d8)

    return diagrams


def box_anchor(b: Box, target: Box) -> Tuple[int, int]:
    cx, cy = b.x + b.w // 2, b.y + b.h // 2
    tx, ty = target.x + target.w // 2, target.y + target.h // 2
    dx, dy = tx - cx, ty - cy
    if abs(dx) >= abs(dy):
        return (b.x + b.w, cy) if dx >= 0 else (b.x, cy)
    return (cx, b.y + b.h) if dy >= 0 else (cx, b.y)


def orthogonal_points(p1: Tuple[int, int], p2: Tuple[int, int]) -> List[Tuple[int, int]]:
    x1, y1 = p1
    x2, y2 = p2
    if x1 == x2 or y1 == y2:
        return [p1, p2]
    if abs(x2 - x1) >= abs(y2 - y1):
        mx = (x1 + x2) // 2
        return [(x1, y1), (mx, y1), (mx, y2), (x2, y2)]
    my = (y1 + y2) // 2
    return [(x1, y1), (x1, my), (x2, my), (x2, y2)]


def render_svg(spec: DiagramSpec) -> str:
    bmap = {b.id: b for b in spec.boxes}
    lines: List[str] = [
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}">',
        '<defs>',
        '  <marker id="arr" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">',
        '    <path d="M 0 1 L 10 5 L 0 9 z" fill="#334155"/>',
        '  </marker>',
        '  <marker id="arr-red" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">',
        '    <path d="M 0 1 L 10 5 L 0 9 z" fill="#B91C1C"/>',
        '  </marker>',
        '  <marker id="arr-blue" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">',
        '    <path d="M 0 1 L 10 5 L 0 9 z" fill="#1D4ED8"/>',
        '  </marker>',
        '  <marker id="arr-green" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">',
        '    <path d="M 0 1 L 10 5 L 0 9 z" fill="#15803D"/>',
        '  </marker>',
        '  <marker id="arr-amber" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">',
        '    <path d="M 0 1 L 10 5 L 0 9 z" fill="#A16207"/>',
        '  </marker>',
        '</defs>',
        '<style>',
        '  text { font-family: system-ui, -apple-system, "Segoe UI", Roboto, Arial, sans-serif; }',
        '  .title { font-size: 22px; font-weight: 700; fill: #0F172A; }',
        '  .takeaway { font-size: 13.5px; font-weight: 500; fill: #334155; }',
        '  .grp-title { font-size: 13px; font-weight: 700; letter-spacing: 0.02em; }',
        '  .box-title { font-size: 13.5px; font-weight: 700; }',
        '  .box-sub { font-size: 11.5px; font-weight: 400; fill: #1E293B; }',
        '  .badge-txt { font-size: 10px; font-weight: 700; fill: #FFFFFF; }',
        '  .edge-lbl { font-size: 11px; font-weight: 600; fill: #0F172A; }',
        '  .leg { font-size: 11px; fill: #334155; }',
        '</style>',
        f'<rect x="0" y="0" width="{W}" height="{H}" fill="#F8FAFC"/>',
        # Header band
        f'<rect x="0" y="0" width="{W}" height="90" fill="#FFFFFF"/>',
        f'<line x1="0" y1="90" x2="{W}" y2="90" stroke="#CBD5E1" stroke-width="1.5"/>',
        f'<text x="32" y="38" class="title">{html.escape(spec.title)}</text>',
        f'<text x="32" y="68" class="takeaway">{html.escape(spec.takeaway)}</text>',
    ]

    # Render groups first, then non-group shapes
    ordered_boxes = [b for b in spec.boxes if b.shape == "group"] + [b for b in spec.boxes if b.shape != "group"]
    for b in ordered_boxes:
        fill, stroke, tcol = PALETTE[b.color]
        dash = ' stroke-dasharray="7,5"' if b.dashed else ""
        sw = "2.2" if b.shape == "group" else "1.8"
        if b.shape == "group":
            lines.append(f'<rect x="{b.x}" y="{b.y}" width="{b.w}" height="{b.h}" rx="10" fill="{fill}" fill-opacity="0.55" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
            lines.append(f'<text x="{b.x + 14}" y="{b.y + 22}" class="grp-title" fill="{tcol}">{html.escape(b.title)}</text>')
            if b.subtitle:
                lines.append(f'<text x="{b.x + 14}" y="{b.y + 39}" class="box-sub">{html.escape(b.subtitle)}</text>')
        elif b.shape == "oval":
            rx = b.h // 2
            lines.append(f'<rect x="{b.x}" y="{b.y}" width="{b.w}" height="{b.h}" rx="{rx}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
            lines.append(f'<text x="{b.x + b.w // 2}" y="{b.y + b.h // 2 + 5}" text-anchor="middle" class="box-title" fill="{tcol}">{html.escape(b.title)}</text>')
        elif b.shape == "diamond":
            cx, cy = b.x + b.w // 2, b.y + b.h // 2
            pts = f"{cx},{b.y} {b.x + b.w},{cy} {cx},{b.y + b.h} {b.x},{cy}"
            lines.append(f'<polygon points="{pts}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
            lines.append(f'<text x="{cx}" y="{cy - 2}" text-anchor="middle" class="box-title" fill="{tcol}">{html.escape(b.title)}</text>')
            if b.subtitle:
                lines.append(f'<text x="{cx}" y="{cy + 14}" text-anchor="middle" class="box-sub">{html.escape(b.subtitle)}</text>')
        elif b.shape == "io":
            skew = 12
            pts = f"{b.x + skew},{b.y} {b.x + b.w},{b.y} {b.x + b.w - skew},{b.y + b.h} {b.x},{b.y + b.h}"
            lines.append(f'<polygon points="{pts}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
            lines.append(f'<text x="{b.x + 18}" y="{b.y + 23}" class="box-title" fill="{tcol}">{html.escape(b.title)}</text>')
            for idx, subl in enumerate(b.subtitle.split("\n")):
                if subl:
                    lines.append(f'<text x="{b.x + 18}" y="{b.y + 42 + idx * 16}" class="box-sub">{html.escape(subl)}</text>')
        else:
            lines.append(f'<rect x="{b.x}" y="{b.y}" width="{b.w}" height="{b.h}" rx="7" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
            lines.append(f'<text x="{b.x + 12}" y="{b.y + 22}" class="box-title" fill="{tcol}">{html.escape(b.title)}</text>')
            for idx, subl in enumerate(b.subtitle.split("\n")):
                if subl:
                    lines.append(f'<text x="{b.x + 12}" y="{b.y + 41 + idx * 16}" class="box-sub">{html.escape(subl)}</text>')

        if b.badge:
            bw = max(62, len(b.badge) * 7 + 14)
            bx = b.x + b.w - bw - 8
            # Top-right for group containers, bottom-right for regular boxes so title NEVER overlaps badge!
            by = (b.y + 6) if b.shape == "group" else (b.y + b.h - 24)
            lines.append(f'<rect x="{bx}" y="{by}" width="{bw}" height="18" rx="4" fill="{stroke}"/>')
            lines.append(f'<text x="{bx + bw // 2}" y="{by + 12.5}" text-anchor="middle" class="badge-txt">{html.escape(b.badge)}</text>')

    # Render orthogonal edges
    marker_map = {
        "#B91C1C": "arr-red",
        "#1D4ED8": "arr-blue",
        "#15803D": "arr-green",
        "#A16207": "arr-amber",
    }
    for e in spec.edges:
        sb, db = bmap[e.src], bmap[e.dst]
        pts = e.pts if e.pts else orthogonal_points(box_anchor(sb, db), box_anchor(db, sb))
        pstr = " ".join(f"{x},{y}" for x, y in pts)
        dash = ' stroke-dasharray="6,4"' if e.dashed else ""
        mk = marker_map.get(e.color, "arr")
        lines.append(f'<polyline points="{pstr}" fill="none" stroke="{e.color}" stroke-width="2" marker-end="url(#{mk})"{dash}/>')
        if e.label:
            mid = pts[len(pts) // 2]
            prev = pts[max(0, len(pts) // 2 - 1)]
            lx, ly = (mid[0] + prev[0]) // 2, (mid[1] + prev[1]) // 2
            lw = len(e.label) * 6.5 + 10
            lines.append(f'<rect x="{lx - lw/2:.1f}" y="{ly - 11}" width="{lw:.1f}" height="17" rx="3" fill="#FFFFFF" fill-opacity="0.92" stroke="#CBD5E1" stroke-width="0.8"/>')
            lines.append(f'<text x="{lx}" y="{ly + 1}" text-anchor="middle" class="edge-lbl">{html.escape(e.label)}</text>')

    # Compact TA Legend Footer Bar (y=835..890)
    lines.append(f'<rect x="0" y="832" width="{W}" height="68" fill="#FFFFFF"/>')
    lines.append(f'<line x1="0" y1="832" x2="{W}" y2="832" stroke="#CBD5E1" stroke-width="1.2"/>')
    legend_items = [
        ("pink", "Casing/Node"),
        ("orange", "Akuisisi"),
        ("yellow", "DSP & Storage"),
        ("green", "Komunikasi"),
        ("purple", "Daya/Fisik"),
        ("blue", "Pusat (Opsional)"),
        ("gray", "Pengguna"),
    ]
    lx = 32
    for col, lbl in legend_items:
        f, s, _ = PALETTE[col]
        lines.append(f'<rect x="{lx}" y="846" width="16" height="14" rx="3" fill="{f}" stroke="{s}" stroke-width="1.5"/>')
        lines.append(f'<text x="{lx + 22}" y="857" class="leg">{lbl}</text>')
        lx += 132
    lines.append(f'<text x="32" y="882" class="leg">{html.escape(spec.legend_note)}</text>')
    lines.append(f'<text x="{W - 32}" y="882" text-anchor="end" class="leg">SONOMETRI V1 — Editorial Offline SVG (16:9)</text>')
    lines.append('</svg>')
    return "\n".join(lines)


def build_drawio_xml(diagrams: List[DiagramSpec]) -> str:
    root = ET.Element("mxfile", host="SONOMETRI-Generator", modified="2026-12-10T12:00:00Z", version="24.0.0", type="device")
    for idx, spec in enumerate(diagrams, start=1):
        diag = ET.SubElement(root, "diagram", id=f"page_{idx}_{spec.slug}", name=spec.page_name)
        model = ET.SubElement(diag, "mxGraphModel", dx="1600", dy="900", grid="1", gridSize="10",
                              guides="1", tooltips="1", connect="1", arrows="1", fold="1",
                              page="1", pageScale="1", pageWidth=str(W), pageHeight=str(H))
        mroot = ET.SubElement(model, "root")
        ET.SubElement(mroot, "mxCell", id="0")
        ET.SubElement(mroot, "mxCell", id="1", parent="0")

        # Title header cell
        c_title = ET.SubElement(
            mroot, "mxCell", id=f"title_{idx}",
            value=f"{spec.title}\n{spec.takeaway}",
            style="rounded=0;whiteSpace=wrap;html=1;align=left;verticalAlign=middle;fillColor=#FFFFFF;strokeColor=#CBD5E1;fontStyle=1;fontSize=14;",
            vertex="1", parent="1",
        )
        ET.SubElement(c_title, "mxGeometry", x="20", y="10", width="1560", height="72", **{"as": "geometry"})

        ordered_boxes = [b for b in spec.boxes if b.shape == "group"] + [b for b in spec.boxes if b.shape != "group"]
        for b in ordered_boxes:
            fill, stroke, tcol = PALETTE[b.color]
            shape_style = "rounded=1;"
            if b.shape == "oval":
                shape_style = "ellipse;"
            elif b.shape == "diamond":
                shape_style = "rhombus;"
            elif b.shape == "io":
                shape_style = "shape=parallelogram;perimeter=parallelogramPerimeter;fixedSize=1;"
            elif b.shape == "group":
                shape_style = "rounded=1;verticalAlign=top;align=left;spacingLeft=10;spacingTop=6;fontStyle=1;"
            dash_style = "dashed=1;" if b.dashed else "dashed=0;"
            badge_str = f" [{b.badge}]" if b.badge else ""
            val = f"{b.title}{badge_str}" + (f"\n{b.subtitle}" if b.subtitle else "")
            style = (
                f"{shape_style}whiteSpace=wrap;html=1;fillColor={fill};strokeColor={stroke};"
                f"fontColor={tcol};strokeWidth=2;{dash_style}shadow=0;"
            )
            cell = ET.SubElement(mroot, "mxCell", id=f"n_{idx}_{b.id}", value=val, style=style, vertex="1", parent="1")
            ET.SubElement(cell, "mxGeometry", x=str(b.x), y=str(b.y), width=str(b.w), height=str(b.h), **{"as": "geometry"})

        for e_i, e in enumerate(spec.edges):
            dash_s = "dashed=1;" if e.dashed else "dashed=0;"
            estyle = f"edgeStyle=orthogonalEdgeStyle;rounded=0;orthogonalLoop=1;jettySize=auto;html=1;strokeColor={e.color};strokeWidth=2;{dash_s}"
            ecell = ET.SubElement(
                mroot, "mxCell", id=f"e_{idx}_{e_i}", value=e.label, style=estyle,
                edge="1", parent="1", source=f"n_{idx}_{e.src}", target=f"n_{idx}_{e.dst}"
            )
            ET.SubElement(ecell, "mxGeometry", relative="1", **{"as": "geometry"})

    ET.indent(root, space="  ")
    return '<?xml version="1.0" encoding="UTF-8"?>\n' + ET.tostring(root, encoding="unicode")


def render_standalone_html(spec: DiagramSpec, svg_text: str) -> str:
    return f"""<!doctype html>
<html lang="id">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>{html.escape(spec.title)} — SONOMETRI</title>
<style>
  *{{box-sizing:border-box;font-family:system-ui,-apple-system,"Segoe UI",Roboto,Arial,sans-serif}}
  body{{margin:0;padding:18px;background:#0F172A;color:#F8FAFC}}
  .bar{{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:10px;margin-bottom:14px}}
  a{{color:#38BDF8;text-decoration:none;font-weight:600}} a:hover{{text-decoration:underline}}
  .frame{{background:#FFFFFF;border-radius:12px;padding:8px;max-width:1640px;margin:0 auto;box-shadow:none;border:1px solid #334155}}
  svg{{width:100%;height:auto;display:block}}
  .meta{{max-width:1640px;margin:10px auto 0;color:#94A3B8;font-size:13px}}
</style>
</head>
<body>
<div class="bar">
  <div><strong>{html.escape(spec.title)}</strong></div>
  <div><a href="index.html">&larr; Kembali ke Indeks Semua Diagram (Offline)</a> | <a href="{spec.slug}.svg" download>Unduh SVG</a> | <a href="{spec.slug}.png" download>Unduh PNG</a></div>
</div>
<div class="frame">{svg_text}</div>
<div class="meta">Takeaway: {html.escape(spec.takeaway)} | Sumber editable: <code>SONOMETRI.drawio</code> (halaman <code>{spec.page_name}</code>). Zero CDN / 100% offline.</div>
</body>
</html>
"""


def render_index_html(diagrams: List[DiagramSpec]) -> str:
    cards = []
    for spec in diagrams:
        cards.append(f"""
  <article class="card">
    <h2>{html.escape(spec.title)}</h2>
    <p>{html.escape(spec.takeaway)}</p>
    <a href="{spec.slug}.html"><img src="{spec.slug}.svg" alt="{html.escape(spec.title)}"></a>
    <div class="links">
      <a class="btn" href="{spec.slug}.html">Buka Halaman Mandiri</a>
      <a class="btn sec" href="{spec.slug}.svg">SVG</a>
      <a class="btn sec" href="{spec.slug}.png">PNG</a>
    </div>
  </article>""")
    return f"""<!doctype html>
<html lang="id">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SONOMETRI — Indeks 8 Diagram Arsitektur &amp; Verifikasi (Offline)</title>
<style>
  *{{box-sizing:border-box;font-family:system-ui,-apple-system,"Segoe UI",Roboto,Arial,sans-serif}}
  body{{margin:0;padding:24px;background:#0F172A;color:#F8FAFC}}
  header{{max-width:1440px;margin:0 auto 24px;border-bottom:1px solid #334155;padding-bottom:16px}}
  h1{{margin:0 0 8px;font-size:26px}} .sub{{color:#94A3B8;font-size:14px;margin:0}}
  .grid{{display:grid;grid-template-columns:repeat(auto-fit,minmax(560px,1fr));gap:20px;max-width:1440px;margin:0 auto}}
  .card{{background:#1E293B;border:1px solid #334155;border-radius:12px;padding:16px}}
  .card h2{{margin:0 0 6px;font-size:17px;color:#F8FAFC}}
  .card p{{margin:0 0 12px;font-size:13px;color:#CBD5E1;line-height:1.45}}
  .card img{{width:100%;height:auto;border-radius:8px;background:#FFFFFF;border:1px solid #475569;display:block}}
  .links{{display:flex;gap:8px;margin-top:12px;flex-wrap:wrap}}
  .btn{{background:#0284C7;color:#FFFFFF;padding:6px 12px;border-radius:6px;font-size:12.5px;font-weight:600;text-decoration:none}}
  .btn.sec{{background:#334155;color:#E2E8F0}}
</style>
</head>
<body>
<header>
  <h1>SONOMETRI V1 — Paket 8 Diagram Sistem (100% Offline, Tanpa CDN)</h1>
  <p class="sub">Sumber editable multi-halaman: <code>SONOMETRI.drawio</code> | Semua ID langkah operasional terhubung dua arah ke kode C++ via <code>FLOW_TRACE.csv</code>.</p>
</header>
<main class="grid">{''.join(cards)}
</main>
</body>
</html>
"""


def render_png_via_pillow(spec: DiagramSpec, out_png: Path) -> None:
    """High-DPI crisp 1600x900 PNG renderer using Pillow (zero external browser/CDN dependency)."""
    from PIL import Image, ImageDraw, ImageFont

    img = Image.new("RGB", (W, H), "#F8FAFC")
    dr = ImageDraw.Draw(img)

    def load_font(size: int, bold: bool = False):
        candidates = [
            "C:/Windows/Fonts/segoeuib.ttf" if bold else "C:/Windows/Fonts/segoeui.ttf",
            "C:/Windows/Fonts/arialbd.ttf" if bold else "C:/Windows/Fonts/arial.ttf",
        ]
        for path in candidates:
            if os.path.exists(path):
                return ImageFont.truetype(path, size)
        return ImageFont.load_default()

    f_title = load_font(22, True)
    f_take  = load_font(13, False)
    f_bttl  = load_font(13, True)
    f_bsub  = load_font(11, False)
    f_badge = load_font(10, True)
    f_edge  = load_font(11, True)
    f_leg   = load_font(11, False)

    # Header
    dr.rectangle([0, 0, W, 90], fill="#FFFFFF")
    dr.line([0, 90, W, 90], fill="#CBD5E1", width=2)
    dr.text((32, 16), spec.title, fill="#0F172A", font=f_title)
    dr.text((32, 52), spec.takeaway, fill="#334155", font=f_take)

    def draw_dashed_rect(x0, y0, x1, y1, color, width=2, dash=8):
        for seg in [((x0, y0), (x1, y0)), ((x1, y0), (x1, y1)), ((x1, y1), (x0, y1)), ((x0, y1), (x0, y0))]:
            (ax, ay), (bx, by) = seg
            dist = max(abs(bx - ax), abs(by - ay))
            if dist == 0:
                continue
            steps = int(dist // (dash * 2)) + 1
            for s in range(steps):
                t0 = min(1.0, (s * 2 * dash) / dist)
                t1 = min(1.0, ((s * 2 + 1) * dash) / dist)
                dr.line([ax + (bx - ax) * t0, ay + (by - ay) * t0,
                         ax + (bx - ax) * t1, ay + (by - ay) * t1], fill=color, width=width)

    ordered_boxes = [b for b in spec.boxes if b.shape == "group"] + [b for b in spec.boxes if b.shape != "group"]
    bmap = {b.id: b for b in spec.boxes}

    for b in ordered_boxes:
        fill, stroke, tcol = PALETTE[b.color]
        x0, y0, x1, y1 = b.x, b.y, b.x + b.w, b.y + b.h
        if b.shape == "oval":
            dr.rounded_rectangle([x0, y0, x1, y1], radius=b.h // 2, fill=fill, outline=stroke, width=2)
            dr.text((b.x + 14, b.y + b.h // 2 - 8), b.title, fill=tcol, font=f_bttl)
        elif b.shape == "diamond":
            cx, cy = b.x + b.w // 2, b.y + b.h // 2
            dr.polygon([(cx, y0), (x1, cy), (cx, y1), (x0, cy)], fill=fill, outline=stroke)
            dr.text((b.x + 48, cy - 14), b.title, fill=tcol, font=f_bttl)
            if b.subtitle:
                dr.text((b.x + 36, cy + 4), b.subtitle, fill="#1E293B", font=f_bsub)
        elif b.shape == "io":
            skew = 12
            dr.polygon([(x0 + skew, y0), (x1, y0), (x1 - skew, y1), (x0, y1)], fill=fill, outline=stroke)
            dr.text((x0 + 18, y0 + 8), b.title, fill=tcol, font=f_bttl)
            for idx, subl in enumerate(b.subtitle.split("\n")):
                if subl:
                    dr.text((x0 + 18, y0 + 28 + idx * 15), subl, fill="#1E293B", font=f_bsub)
        else:
            dr.rounded_rectangle([x0, y0, x1, y1], radius=8, fill=fill, outline=None if b.dashed else stroke, width=2)
            if b.dashed:
                draw_dashed_rect(x0, y0, x1, y1, stroke, width=2)
            dr.text((x0 + 12, y0 + 8), b.title, fill=tcol, font=f_bttl)
            for idx, subl in enumerate(b.subtitle.split("\n")):
                if subl:
                    dr.text((x0 + 12, y0 + 28 + idx * 15), subl, fill="#1E293B", font=f_bsub)

        if b.badge:
            bw = max(62, len(b.badge) * 7 + 14)
            bx = x1 - bw - 8
            by = (y0 + 6) if b.shape == "group" else (y1 - 24)
            dr.rounded_rectangle([bx, by, bx + bw, by + 18], radius=4, fill=stroke)
            dr.text((bx + 6, by + 3), b.badge, fill="#FFFFFF", font=f_badge)

    # Edges
    for e in spec.edges:
        sb, db = bmap[e.src], bmap[e.dst]
        pts = e.pts if e.pts else orthogonal_points(box_anchor(sb, db), box_anchor(db, sb))
        for p_a, p_b in zip(pts[:-1], pts[1:]):
            dr.line([p_a, p_b], fill=e.color, width=2)
        # Arrowhead at final segment
        px, py = pts[-2]
        ex, ey = pts[-1]
        dx, dy = ex - px, ey - py
        mag = max(1.0, (dx * dx + dy * dy) ** 0.5)
        ux, uy = dx / mag, dy / mag
        p_left = (ex - ux * 10 - uy * 5, ey - uy * 10 + ux * 5)
        p_right = (ex - ux * 10 + uy * 5, ey - uy * 10 - ux * 5)
        dr.polygon([(ex, ey), p_left, p_right], fill=e.color)
        if e.label:
            mid = pts[len(pts) // 2]
            prev = pts[max(0, len(pts) // 2 - 1)]
            lx, ly = (mid[0] + prev[0]) // 2, (mid[1] + prev[1]) // 2
            lw = int(len(e.label) * 6.5 + 10)
            dr.rectangle([lx - lw // 2, ly - 10, lx + lw // 2, ly + 8], fill="#FFFFFF", outline="#CBD5E1")
            dr.text((lx - lw // 2 + 5, ly - 8), e.label, fill="#0F172A", font=f_edge)

    # Legend footer
    dr.rectangle([0, 832, W, H], fill="#FFFFFF")
    dr.line([0, 832, W, 832], fill="#CBD5E1", width=1)
    legend_items = [
        ("pink", "Casing/Node"), ("orange", "Akuisisi"), ("yellow", "DSP & Storage"),
        ("green", "Komunikasi"), ("purple", "Daya/Fisik"), ("blue", "Pusat (Opsional)"), ("gray", "Pengguna"),
    ]
    lx = 32
    for col, lbl in legend_items:
        f, s, _ = PALETTE[col]
        dr.rectangle([lx, 846, lx + 16, 860], fill=f, outline=s, width=2)
        dr.text((lx + 22, 845), lbl, fill="#334155", font=f_leg)
        lx += 132
    dr.text((32, 870), spec.legend_note, fill="#334155", font=f_leg)
    img.save(out_png, format="PNG")


def main() -> None:
    out_dir = Path(__file__).resolve().parents[1] / "docs" / "diagrams"
    out_dir.mkdir(parents=True, exist_ok=True)
    diagrams = make_diagrams()

    # 1. Editable multi-page SONOMETRI.drawio
    drawio_xml = build_drawio_xml(diagrams)
    drawio_path = out_dir / "SONOMETRI.drawio"
    drawio_path.write_text(drawio_xml, encoding="utf-8")
    print(f"Wrote {drawio_path.name} ({len(drawio_xml):,} chars, {len(diagrams)} pages)")

    # 2. Per-diagram SVG, standalone offline HTML, and crisp 1600x900 PNG
    for spec in diagrams:
        svg_text = render_svg(spec)
        (out_dir / f"{spec.slug}.svg").write_text(svg_text, encoding="utf-8")
        (out_dir / f"{spec.slug}.html").write_text(render_standalone_html(spec, svg_text), encoding="utf-8")
        render_png_via_pillow(spec, out_dir / f"{spec.slug}.png")
        print(f"Generated {spec.slug}.svg / .html / .png")

    # 3. Offline hub index.html
    (out_dir / "index.html").write_text(render_index_html(diagrams), encoding="utf-8")
    print("Generated docs/diagrams/index.html (100% offline)")


if __name__ == "__main__":
    main()
