#!/usr/bin/env python3
"""
SONOMETRI V1 — Audited ISO-Compliant 8-Diagram Editorial Suite Generator.

Generates from one canonical model (guaranteeing 0% label drift):
  1. SONOMETRI/docs/diagrams/SONOMETRI.drawio   (8-page editable draw.io XML w/ native ISO shapes & waypoints)
  2. SONOMETRI/docs/diagrams/01..08_*.svg       (vector SVGs w/ word-wrapped text & zero overlap)
  3. SONOMETRI/docs/diagrams/01..08_*.html      (standalone offline HTML, ZERO CDN)
  4. SONOMETRI/docs/diagrams/index.html         (offline diagram hub)
  5. SONOMETRI/docs/diagrams/01..08_*.png       (crisp high-DPI PNG exports)

Supported ISO Flowchart Shapes (matching user reference chart 1:1):
  - oval      : Terminator Symbol (Mulai / Selesai)
  - connector : On-page Connector Symbol (lingkaran A/B/C/D)
  - prep      : Preparation Symbol (segi enam / hexagon)
  - io        : Input-Output Symbol (jajar genjang / parallelogram)
  - process   : Processing Symbol (persegi panjang tegas)
  - predef    : Predefined Process Symbol (persegi panjang + dua garis vertikal)
  - diamond   : Decision Symbol (belah ketupat + label Ya/Tidak)
  - display   : Display Symbol (layar OLED / monitor)
  - disk      : Disk & On-line Storage Symbol (silinder horizontal lengkung)
  - document  : Document Symbol (kotak bergelombang bawah untuk file CSV)
  - rect/group/note : Arsitektur blok & kontainer swimlane

TA Color Palette (harmonious, high-contrast):
  - pink   : Batas fisik node / casing
  - orange : Akuisisi (INMP441, I2S/DMA, mikrofon)
  - yellow : Pengolahan & penyimpanan lokal (DSP, LittleFS, microSD, NVS)
  - green  : Komunikasi & antarmuka lokal (Wi-Fi, Web UI, OLED, CSV, GNSS)
  - purple : Daya, inisialisasi boot & kontrol fisik (5V/3.3V, gasket, IP54)
  - blue   : Sistem pusat / traceability
  - gray   : Pengguna / Terminator
  - red    : Penanganan galat / kondisi gagal / warning
"""

from __future__ import annotations

import html
import math
import os
import textwrap
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Tuple

# EXACT pixel-sampled TA palette from user reference diagram:
# All borders, text, and arrows are SOLID BLACK (#000000).
# (inner_fill, border_black, text_black)
PALETTE: Dict[str, Tuple[str, str, str]] = {
    "pink":   ("#FFCCCC", "#000000", "#000000"),  # Node / Casing
    "orange": ("#FFCC99", "#000000", "#000000"),  # Akuisisi (inner)
    "yellow": ("#FFFF99", "#000000", "#000000"),  # Pengolahan & Penyimpanan Lokal (inner)
    "green":  ("#99FF99", "#000000", "#000000"),  # Komunikasi & UI Lokal (inner)
    "purple": ("#CC99FF", "#000000", "#000000"),  # Daya, Boot & Kontrol Fisik (inner)
    "blue":   ("#99CCFF", "#000000", "#000000"),  # Sistem Pusat / Decision (inner)
    "cyan":   ("#99CCFF", "#000000", "#000000"),  # Decision (matches reference blue inner!)
    "teal":   ("#E6E6E6", "#000000", "#000000"),  # Terminator Mulai/Selesai (clean gray!)
    "gray":     ("#E6E6E6", "#000000", "#000000"),  # Sistem Penuh / Terminator
    "darkgray": ("#BDBDBD", "#000000", "#000000"),  # Keluaran Lokal Node (Abu lebih gelap)
    "white":    ("#FFFFFF", "#000000", "#000000"),  # Neutral white container
    "red":    ("#FFCCCC", "#000000", "#000000"),  # Error / Alert (matches reference pink)
}

# EXACT outer container fills sampled from user reference diagram:
GROUP_BG_TINT: Dict[str, str] = {
    "pink":   "#FFCCCC",  # Node Pemantauan (casing)
    "orange": "#FFE6CC",  # Sistem Akuisisi Data outer
    "yellow": "#FFFFCC",  # Sistem Pengolahan Data outer
    "green":  "#CCFFCC",  # Sistem Pengiriman Data outer
    "purple": "#E5CCFF",  # Sistem Sumber Daya & Kondisi Fisik outer
    "blue":   "#CCE5FF",  # Sistem Pusat outer
    "red":    "#FFCCCC",
    "white":  "#FFFFFF",
    "gray":     "#F3F3F3",
    "darkgray": "#D4D4D4",
    "cyan":     "#CCE5FF",
    "teal":   "#F3F3F3",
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
    shape: str = "rect"  # rect|group|oval|connector|prep|io|process|predef|diamond|display|disk|document|note
    dashed: bool = False
    badge: str = ""
    font_size: int = 0  # 0 = auto-fit 13..10 px; >0 = preferred larger font for Level 0/1 boxes


@dataclass
class Edge:
    src: str
    dst: str
    label: str = ""
    dashed: bool = False
    color: str = "#000000"
    pts: List[Tuple[int, int]] = field(default_factory=list)
    label_pos: Tuple[int, int] | None = None
    arrow: bool = True
    target_is_point: bool = False
    label_boxed: bool = True      # False = clean floating text directly above arrow (like Level 0 reference!)
    label_align: str = "middle"   # middle | start | end


@dataclass
class DiagramSpec:
    slug: str
    page_name: str
    title: str
    takeaway: str
    boxes: List[Box]
    edges: List[Edge]
    width: int = 1600
    height: int = 900
    legend_note: str = "Warna dan border hitam solid mengikuti palet acuan TA | Status provisional atau belum diuji dinyatakan langsung pada teks label"


def make_diagrams() -> List[DiagramSpec]:
    diagrams: List[DiagramSpec] = []

    # Shared 5-in / 5-out boundary labels preserved PIXEL-FOR-PIXEL across Level 0 -> 1 -> 2 -> 3
    # Locked unified canvas: 2240 x 940 | Locked Gray full-system frame: (320, 108, 1520, 728)
    IN_1 = "Gelombang suara lalu lintas"
    IN_2 = "Tangkapan kamera lalu lintas"
    IN_3 = "Sinyal satelit GPS"
    IN_4 = "Daya listrik"
    IN_5 = "Konfigurasi dan kueri pengguna"

    OUT_1 = "LAeq, LZeq 10 detik, dan frekuensi dominan"
    OUT_2 = "Rekap jumlah kendaraan per jenis format JSON"
    OUT_3 = "Koordinat GPS lintang dan bujur titik pantau"
    OUT_4 = "Status perangkat, memori, dan estimasi baterai"
    OUT_5 = "Tampilan layar lokal dan ekspor CSV"

    # =========================================================================
    # DIAGRAM 1a: Block Diagram LEVEL 0 (Gray Full System — Locked Coordinates!)
    # =========================================================================
    d1a = DiagramSpec(
        slug="01a_block_level0",
        page_name="01a_Block_Level0",
        title="01a. Block Diagram Level 0: Sistem Monitoring Kebisingan Lingkungan",
        takeaway="",
        width=2240,
        height=940,
        legend_note="Level 0 Kotak Abu Sistem Penuh: Ukuran dan letak kotak serta 5 panah masukan dan 5 panah keluaran dikunci identik dari Level 0 sampai Level 3",
        boxes=[
            Box("sys0", 320, 108, 1520, 728, "Sistem Monitoring Kebisingan Lingkungan", "", "gray", "rect", False, "", 60),
        ],
        edges=[
            # 5 Compact External Input Arrows (x: 24 -> 320, locked y across all 4 levels!)
            Edge("", "sys0", IN_1, False, "#000000", [(24, 264), (320, 264)], (30, 250), True, False, False, "start"),
            Edge("", "sys0", IN_2, False, "#000000", [(24, 398), (320, 398)], (30, 384), True, False, False, "start"),
            Edge("", "sys0", IN_3, False, "#000000", [(24, 532), (320, 532)], (30, 518), True, False, False, "start"),
            Edge("", "sys0", IN_4, False, "#000000", [(24, 716), (320, 716)], (30, 702), True, False, False, "start"),
            Edge("", "sys0", IN_5, False, "#000000", [(24, 804), (320, 804)], (30, 790), True, False, False, "start"),

            # 5 Compact External Output Arrows (x: 1840 -> 2216, locked y across all 4 levels!)
            Edge("sys0", "", OUT_1, False, "#000000", [(1840, 264), (2216, 264)], (1856, 250), True, True, False, "start"),
            Edge("sys0", "", OUT_2, False, "#000000", [(1840, 398), (2216, 398)], (1856, 384), True, True, False, "start"),
            Edge("sys0", "", OUT_3, False, "#000000", [(1840, 466), (2216, 466)], (1856, 452), True, True, False, "start"),
            Edge("sys0", "", OUT_4, False, "#000000", [(1840, 532), (2216, 532)], (1856, 518), True, True, False, "start"),
            Edge("sys0", "", OUT_5, False, "#000000", [(1840, 716), (2216, 716)], (1856, 702), True, True, False, "start"),
        ],
    )
    diagrams.append(d1a)

    # =========================================================================
    # DIAGRAM 1b: Block Diagram LEVEL 1 (Gray Box Opens into Locked Subsystems!)
    # Power arrows use "Power Supply" (no voltage numbers at Level 1!)
    # =========================================================================
    d1b = DiagramSpec(
        slug="01b_block_level1",
        page_name="01b_Block_Level1",
        title="01b. Block Diagram Level 1: Pemecahan Sistem Menjadi Node dan Sistem Pusat Web",
        takeaway="",
        width=2240,
        height=940,
        legend_note="Penurunan Level 0 ke Level 1: Kotak abu terbuka menjadi Node Pemantauan Pink, Sistem Pusat Web Biru, dan Tampilan Layar Lokal Abu Gelap",
        boxes=[
            # Outer Gray Full-System Boundary — EXACT SAME (320, 108, 1520, 728) as Level 0!
            Box("sys1_frame", 320, 108, 1520, 728, "Sistem Monitoring Kebisingan Lingkungan SONOMETRI", "", "gray", "group", False),
            # Pink Node Casing — LOCKED (338, 144, 1146, 676)
            Box("casing1", 338, 144, 1146, 676, "Node Pemantauan SONOMETRI di Dalam Casing", "", "pink", "group", False),

            # 4 Locked Subsystem Rectangles inside Pink Node (Large clear fonts!)
            Box("sub_acq",  356, 186, 198, 424, "Sistem Akuisisi Data", "", "orange", "rect", False, "", 22),
            Box("sub_proc", 600, 186, 622, 424, "Sistem Pengolahan Data\ndan Penyimpanan Lokal", "", "yellow", "rect", False, "", 30),
            Box("sub_comm", 1268, 186, 198, 424, "Sistem Komunikasi\ndan Antarmuka Lokal", "", "green", "rect", False, "", 20),
            Box("sub_pwr",  600, 646, 622, 140, "Sistem Sumber Daya dan Estimasi Baterai", "", "purple", "rect", False, "", 24),

            # Right inside Gray Full System: Blue Sistem Pusat Web + Local Output Interface (Darker Gray!)
            Box("sub_srv", 1548, 186, 274, 424, "Sistem Pusat Web", "", "blue", "rect", False, "", 24),
            Box("sub_loc", 1548, 646, 274, 140, "Tampilan Layar Lokal", "", "darkgray", "rect", False, "", 22),
        ],
        edges=[
            # 5 Exact External Input Arrows (identical y positions to Level 0!)
            Edge("", "sub_acq", IN_1, False, "#000000", [(24, 264), (356, 264)], (30, 250), True, False, False, "start"),
            Edge("", "sub_acq", IN_2, False, "#000000", [(24, 398), (356, 398)], (30, 384), True, False, False, "start"),
            Edge("", "sub_acq", IN_3, False, "#000000", [(24, 532), (356, 532)], (30, 518), True, False, False, "start"),
            Edge("", "sub_pwr", IN_4, False, "#000000", [(24, 716), (600, 716)], (30, 702), True, False, False, "start"),
            Edge("", "sub_loc", IN_5, False, "#000000", [(24, 804), (1685, 804), (1685, 786)], (30, 790), True, False, False, "start"),

            # Internal Subsystem Arrows (separate solid black arrows, Power Supply labels!)
            Edge("sub_acq", "sub_proc", "Audio",  False, "#000000", [(554, 264), (600, 264)], (577, 248)),
            Edge("sub_acq", "sub_proc", "Kamera", False, "#000000", [(554, 398), (600, 398)], (577, 382)),
            Edge("sub_acq", "sub_proc", "GPS",    False, "#000000", [(554, 532), (600, 532)], (577, 516)),
            Edge("sub_proc", "sub_comm", "Hasil JSON", False, "#000000", [(1222, 330), (1268, 330)], (1245, 314)),
            Edge("sub_comm", "sub_proc", "Atur",       False, "#000000", [(1268, 456), (1222, 456)], (1245, 440)),
            Edge("sub_pwr", "sub_acq", "Power Supply", False, "#000000", [(600, 678), (455, 678), (455, 610)], (455, 642)),
            Edge("sub_pwr", "sub_proc", "Power Supply", False, "#000000", [(911, 646), (911, 610)], (965, 628)),
            Edge("sub_pwr", "sub_comm", "Power Supply", False, "#000000", [(1222, 678), (1367, 678), (1367, 610)], (1367, 642)),

            # Node -> Blue Central Web Server & Local Interface (separate parallel arrows!)
            Edge("sub_comm", "sub_srv", "Kirim JSON", False, "#000000", [(1466, 330), (1548, 330)], (1507, 314)),
            Edge("sub_comm", "sub_loc", "Lokal", False, "#000000", [(1466, 510), (1504, 510), (1504, 700), (1548, 700)], (1504, 628)),
            Edge("sub_loc", "sub_comm", "Kueri", False, "#000000", [(1548, 742), (1526, 742), (1526, 456), (1466, 456)], (1526, 560)),

            # 5 Exact External Output Arrows (identical y positions to Level 0!)
            Edge("sub_srv", "", OUT_1, False, "#000000", [(1822, 264), (2216, 264)], (1856, 250), True, True, False, "start"),
            Edge("sub_srv", "", OUT_2, False, "#000000", [(1822, 398), (2216, 398)], (1856, 384), True, True, False, "start"),
            Edge("sub_srv", "", OUT_3, False, "#000000", [(1822, 466), (2216, 466)], (1856, 452), True, True, False, "start"),
            Edge("sub_srv", "", OUT_4, False, "#000000", [(1822, 532), (2216, 532)], (1856, 518), True, True, False, "start"),
            Edge("sub_loc", "", OUT_5, False, "#000000", [(1822, 716), (2216, 716)], (1856, 702), True, True, False, "start"),
        ],
    )
    diagrams.append(d1b)

    # =========================================================================
    # DIAGRAM 1 (Level 2): EXACT SAME Locked Subsystem Coordinates as Level 1!
    # Every subsystem rectangle keeps the exact (x, y, w, h) and opens internally.
    # =========================================================================
    d1 = DiagramSpec(
        slug="01_block_esp32s3",
        page_name="01c_Block_Level2_ESP32S3",
        title="01c. Block Diagram Level 2: Arsitektur Modul ESP32-S3, microSD, dan Sistem Pusat Web",
        takeaway="",
        width=2240,
        height=940,
        legend_note="Penurunan Level 1 ke Level 2: Ukuran dan posisi seluruh kotak subsistem identik | Semua blok kuning di dalam Penyimpanan Lokal dan terhubung ke 5 keluaran",
        boxes=[
            # Outer Gray Full System & Pink Node — LOCKED IDENTICAL COORDINATES!
            Box("sys2_frame", 320, 108, 1520, 728, "Sistem Monitoring Kebisingan Lingkungan SONOMETRI", "", "gray", "group", False),
            Box("casing", 338, 144, 1146, 676, "Node Pemantauan SONOMETRI di Dalam Casing Target IP54", "", "pink", "group", False),

            # Orange Akuisisi — LOCKED (356, 186, 198, 424)
            Box("grp_acq", 356, 186, 198, 424, "Sistem Akuisisi Data", "", "orange", "group", False),
            Box("mic",  370, 222, 170, 84, "Mikrofon Suara INMP441", "", "orange", "rect", False),
            Box("cam",  370, 356, 170, 84, "Kamera OV5640", "", "orange", "rect", False),
            Box("gnss", 370, 490, 170, 84, "Modul Penerima GPS", "", "orange", "rect", False),

            # Yellow Pengolahan & Penyimpanan Lokal — LOCKED (600, 186, 622, 424)
            Box("esp32", 600, 186, 622, 424, "Sistem Pengolahan dan Penyimpanan Lokal ESP32-S3 dan microSD", "", "yellow", "group", False),
            Box("i2s", 614, 222, 106, 84, "ESP32-S3: I2S 48 kHz", "", "yellow", "rect", False),
            Box("dsp", 736, 222, 108, 84, "ESP32-S3: DSP 10 Detik", "", "yellow", "rect", False),
            Box("q10", 860, 222, 106, 84, "ESP32-S3: Waiting Buffer", "", "yellow", "rect", False),
            Box("lfs", 982, 222, 106, 84, "ESP32-S3: LittleFS 62 Hari", "", "yellow", "rect", False),
            Box("sd",  1104, 222, 104, 84, "microSD 32 GB di Luar Chip", "", "yellow", "rect", False),
            Box("cam_buf", 614, 356, 352, 84, "ESP32-S3: Hitung Rekap Kendaraan per Jenis di PSRAM", "", "yellow", "rect", False),
            Box("nvs",     614, 490, 352, 84, "ESP32-S3: Memori Pengaturan, NVS, dan Koordinat GPS", "", "yellow", "rect", False),

            # Green Komunikasi Lokal — LOCKED (1268, 186, 198, 424)
            Box("grp_comm", 1268, 186, 198, 424, "Sistem Komunikasi Lokal", "", "green", "group", False),
            Box("web",  1282, 222, 170, 218, "Halaman Web Lokal Wi-Fi Core 1", "", "green", "rect", False),
            Box("oled", 1282, 490, 170, 84,  "Driver Tampilan Layar Lokal dan AUX I2C", "", "green", "rect", False),

            # Purple Sumber Daya — LOCKED (600, 646, 622, 140)
            Box("grp_pwr", 600, 646, 622, 140, "Sistem Sumber Daya", "", "purple", "group", False),
            Box("pwr_in",  616, 686, 260, 74, "Powerbank 5 V dan Regulator 3,3 V", "", "purple", "rect", False),
            Box("pwr_mon", 944, 686, 260, 74, "Estimasi Baterai Software 0 mW NVS", "", "purple", "rect", False),

            # Blue Sistem Pusat Web — LOCKED (1548, 186, 274, 424)
            Box("grp_srv", 1548, 186, 274, 424, "Sistem Pusat Web", "", "blue", "group", False),
            Box("srv_db", 1564, 224, 242, 114, "Penyimpanan Data Terpusat", "", "blue", "rect", False),
            Box("srv_ui", 1564, 376, 242, 206, "Dasbor Web dan Rekap Kendaraan", "", "blue", "rect", False),

            # Local Output Interface — LOCKED (1548, 646, 274, 140) Darker Gray!
            Box("user", 1548, 646, 274, 140, "Tampilan Layar Lokal", "", "darkgray", "rect", False, "", 22),
        ],
        edges=[
            # 5 Exact External Input Arrows (identical y positions to Level 0 & 1!)
            Edge("", "mic",    IN_1, False, "#000000", [(24, 264), (370, 264)], (30, 250), True, False, False, "start"),
            Edge("", "cam",    IN_2, False, "#000000", [(24, 398), (370, 398)], (30, 384), True, False, False, "start"),
            Edge("", "gnss",   IN_3, False, "#000000", [(24, 532), (370, 532)], (30, 518), True, False, False, "start"),
            Edge("", "pwr_in", IN_4, False, "#000000", [(24, 716), (616, 716)], (30, 702), True, False, False, "start"),
            Edge("", "user",   IN_5, False, "#000000", [(24, 804), (1685, 804), (1685, 786)], (30, 790), True, False, False, "start"),

            # Acquisition -> Yellow Container
            Edge("mic",  "i2s",     "I2S",  False, "#000000", [(540, 264), (614, 264)], (577, 248)),
            Edge("cam",  "cam_buf", "DVP",  False, "#000000", [(540, 398), (614, 398)], (577, 382)),
            Edge("gnss", "nvs",     "UART", False, "#000000", [(540, 532), (614, 532)], (577, 516)),

            # Inside Yellow Container (Row 1 Audio -> Storage)
            Edge("i2s", "dsp", "", False, "#000000", [(720, 264), (736, 264)]),
            Edge("dsp", "q10", "", False, "#000000", [(844, 264), (860, 264)]),
            Edge("q10", "lfs", "", False, "#000000", [(966, 264), (982, 264)]),
            Edge("lfs", "sd",  "", False, "#000000", [(1088, 264), (1104, 264)]),

            # Yellow Container <-> Green Container (consistent Atur feedback + Teks JSON, ZERO crossings!)
            Edge("sd",      "web",  "CSV",       False, "#000000", [(1208, 264), (1282, 264)], (1245, 248)),
            Edge("cam_buf", "web",  "Teks JSON", False, "#000000", [(966, 398), (1282, 398)], (1120, 382)),
            Edge("web",     "nvs",  "Atur NVS",  False, "#000000", [(1282, 434), (1246, 434), (1246, 504), (966, 504)], (1120, 488)),
            Edge("nvs",     "oled", "I2C & GPS", False, "#000000", [(966, 548), (1282, 548)], (1120, 532)),
            Edge("oled",    "web",  "Status",    False, "#000000", [(1367, 490), (1367, 440)], (1402, 465)),

            # Power -> Zero-Hardware Battery Estimator -> Node (ZERO dead-ends!)
            Edge("pwr_in",  "pwr_mon", "Model Wh",    False, "#000000", [(876, 723), (944, 723)], (910, 707)),
            Edge("pwr_in",  "nvs",     "3,3 V",       False, "#000000", [(762, 686), (762, 574)], (792, 628)),
            Edge("pwr_mon", "oled",    "Estimasi %",  False, "#000000", [(1074, 686), (1074, 628), (1367, 628), (1367, 574)], (1230, 628)),

            # Green -> Blue Sistem Pusat Web & Local Interface (ZERO crossings!)
            Edge("web",    "srv_db", "Kirim JSON", False, "#000000", [(1452, 281), (1564, 281)], (1508, 265)),
            Edge("srv_db", "srv_ui", "",           False, "#000000", [(1685, 338), (1685, 376)]),
            Edge("web",    "user",   "Wi-Fi",      False, "#000000", [(1452, 360), (1522, 360), (1522, 686), (1548, 686)], (1522, 466)),
            Edge("oled",   "user",   "Layar",      False, "#000000", [(1452, 532), (1498, 532), (1498, 728), (1548, 728)], (1498, 626)),
            Edge("user",   "web",    "Kueri",      False, "#000000", [(1548, 762), (1474, 762), (1474, 418), (1452, 418)], (1474, 668)),

            # 5 Exact External Output Arrows (identical y positions to Level 0 & 1!)
            Edge("srv_db", "", OUT_1, False, "#000000", [(1806, 264), (2216, 264)], (1856, 250), True, True, False, "start"),
            Edge("srv_ui", "", OUT_2, False, "#000000", [(1806, 398), (2216, 398)], (1856, 384), True, True, False, "start"),
            Edge("srv_ui", "", OUT_3, False, "#000000", [(1806, 466), (2216, 466)], (1856, 452), True, True, False, "start"),
            Edge("srv_ui", "", OUT_4, False, "#000000", [(1806, 532), (2216, 532)], (1856, 518), True, True, False, "start"),
            Edge("user",   "", OUT_5, False, "#000000", [(1822, 716), (2216, 716)], (1856, 702), True, True, False, "start"),
        ],
    )
    diagrams.append(d1)

    # =========================================================================
    # DIAGRAM 1d: Block Diagram LEVEL 3 (EXACT SAME Locked Coordinates as L1/L2!)
    # Core 0 vs Core 1 internal pipeline + Local OLED & HP/Laptop split explicitly!
    # =========================================================================
    d1d = DiagramSpec(
        slug="01d_block_level3_internal",
        page_name="01d_Block_Level3_Internal",
        title="01d. Block Diagram Level 3: Rincian Aliran Data Core 0, Core 1, Web, dan OLED Lokal",
        takeaway="",
        width=2240,
        height=940,
        legend_note="Penurunan Level 2 ke Level 3: Ukuran dan posisi seluruh wadah tetap identik | Core 0 dan Core 1 terpisah jelas dengan keluaran lokal OLED dan HP/Laptop",
        boxes=[
            # Outer Gray Full System & Pink Node — LOCKED IDENTICAL COORDINATES!
            Box("sys3_frame", 320, 108, 1520, 728, "Sistem Monitoring Kebisingan Lingkungan SONOMETRI", "", "gray", "group", False),
            Box("casing3", 338, 144, 1146, 676, "Node Pemantauan SONOMETRI Pembagian Core 0 dan Core 1", "", "pink", "group", False),

            # Orange Akuisisi — LOCKED (356, 186, 198, 424)
            Box("l3_acq", 356, 186, 198, 424, "Sistem Akuisisi Data", "", "orange", "group", False),
            Box("c0_dma",  370, 222, 170, 84, "DMA I2S Stereo 48 kHz Core 0", "", "orange", "rect", False),
            Box("aux_cam", 370, 356, 170, 84, "Penghitung Kendaraan Kamera PSRAM", "", "orange", "rect", False),
            Box("aux_gps", 370, 490, 170, 84, "Pembaca Koordinat GPS dan Waktu", "", "orange", "rect", False),

            # Yellow Unit Komputasi & Penyimpanan Lokal — LOCKED (600, 186, 622, 424)
            Box("l3_proc", 600, 186, 622, 424, "Sistem Pengolahan dan Penyimpanan Lokal Core 0 ke Core 1", "", "yellow", "group", False),
            # Row 1: Core 0 DSP
            Box("c0_flt", 614, 222, 188, 96, "Core 0: Unpack 24-Bit, DC Blocker, dan HPF 14 Hz", "", "yellow", "rect", False),
            Box("c0_eng", 818, 222, 188, 96, "Core 0: Filter Bobot A IEC, Jalur Z, Blok 125 ms", "", "yellow", "rect", False),
            Box("c0_10s", 1022, 222, 186, 96, "Core 0: Gabung 80 Blok 10 s dan FFT 4096", "", "yellow", "rect", False),
            # Row 2: Core 1 Storage
            Box("c1_buf", 614, 472, 152, 114, "Core 1: Waiting Buffer 32 dan 60 Data", "", "yellow", "rect", False),
            Box("c1_cod", 778, 472, 134, 114, "Core 1: Kemas Paket SNM1 & CRC32", "", "yellow", "rect", False),
            Box("c1_lfs", 924, 472, 134, 114, "Core 1: Ring LittleFS 62 Hari & NVS", "", "yellow", "rect", False),
            Box("c1_sd",  1070, 472, 138, 114, "Core 1: Salinan microSD 32 GB", "", "yellow", "rect", False),

            # Green Komunikasi Lokal — LOCKED (1268, 186, 198, 424)
            Box("ui_grp", 1268, 186, 198, 424, "Sistem Komunikasi Lokal", "", "green", "group", False),
            Box("ui_web",  1282, 222, 170, 218, "Server Web Lokal Wi-Fi Login dan CSV", "", "green", "rect", False),
            Box("ui_oled", 1282, 490, 170, 84,  "Driver Layar OLED SH1106 LAeq dan Status", "", "green", "rect", False),

            # Purple Sumber Daya — LOCKED (600, 646, 622, 140)
            Box("aux_grp", 600, 646, 622, 140, "Sistem Sumber Daya", "", "purple", "group", False),
            Box("aux_pwr", 616, 686, 260, 74, "Powerbank 5 V dan Regulator 3,3 V", "", "purple", "rect", False),
            Box("aux_ina", 944, 686, 260, 74, "Estimasi Baterai Software 0 mW NVS", "", "purple", "rect", False),

            # Blue Sistem Pusat Web — LOCKED (1548, 186, 274, 424)
            Box("srv3_grp", 1548, 186, 274, 424, "Sistem Pusat Web", "", "blue", "group", False),
            Box("srv3_db",  1564, 224, 242, 114, "Penyimpanan Data Terpusat", "", "blue", "rect", False),
            Box("srv3_ui",  1564, 376, 242, 206, "Dasbor Web dan Rekap Kendaraan", "", "blue", "rect", False),

            # Local Output Split — LOCKED (1548, 646, 274, 140) Darker Gray opens into OLED + HP/Laptop!
            Box("loc3_grp",  1548, 646, 274, 140, "Tampilan Layar Lokal", "", "darkgray", "group", False),
            Box("loc3_oled", 1560, 682, 116, 90, "Layar OLED 1,3 Inci", "", "darkgray", "rect", False),
            Box("loc3_usr",  1692, 682, 116, 90, "HP atau Laptop Wi-Fi", "", "darkgray", "rect", False),
        ],
        edges=[
            # 5 Exact External Input Arrows (identical y positions to Level 0, 1, 2, ZERO crossings!)
            Edge("", "c0_dma",   IN_1, False, "#000000", [(24, 264), (370, 264)], (30, 250), True, False, False, "start"),
            Edge("", "aux_cam",  IN_2, False, "#000000", [(24, 398), (370, 398)], (30, 384), True, False, False, "start"),
            Edge("", "aux_gps",  IN_3, False, "#000000", [(24, 532), (370, 532)], (30, 518), True, False, False, "start"),
            Edge("", "aux_pwr",  IN_4, False, "#000000", [(24, 716), (616, 716)], (30, 702), True, False, False, "start"),
            Edge("", "loc3_usr", IN_5, False, "#000000", [(24, 804), (1750, 804), (1750, 772)], (30, 790), True, False, False, "start"),

            # Acquisition -> Yellow Processing
            Edge("c0_dma",  "c0_flt", "Audio", False, "#000000", [(540, 264), (614, 264)], (577, 248)),
            Edge("aux_cam", "c1_buf", "Teks",  False, "#000000", [(540, 398), (578, 398), (578, 502), (614, 502)], (578, 442)),
            Edge("aux_gps", "c1_buf", "GPS",   False, "#000000", [(540, 532), (614, 532)], (577, 516)),

            # Core 0 DSP Row
            Edge("c0_flt", "c0_eng", "", False, "#000000", [(802, 270), (818, 270)]),
            Edge("c0_eng", "c0_10s", "", False, "#000000", [(1006, 270), (1022, 270)]),

            # Core 0 -> Core 1 handoff (clean corridor y=366)
            Edge("c0_10s", "c1_buf", "Waiting Buffer 10 s Core 0 ke Core 1", False, "#000000", [(1115, 318), (1115, 366), (690, 366), (690, 472)], (900, 352)),

            # Core 1 Storage Row
            Edge("c1_buf", "c1_cod", "", False, "#000000", [(766, 529), (778, 529)]),
            Edge("c1_cod", "c1_lfs", "", False, "#000000", [(912, 529), (924, 529)]),
            Edge("c1_lfs", "c1_sd",  "", False, "#000000", [(1058, 529), (1070, 529)]),

            # Yellow <-> Green (Web, OLED & consistent Atur feedback, ZERO crossings!)
            Edge("c0_10s",  "ui_web",  "Live 10 s", False, "#000000", [(1208, 270), (1282, 270)], (1245, 254)),
            Edge("ui_web",  "c1_lfs",  "Atur NVS",  False, "#000000", [(1282, 404), (1000, 404), (1000, 472)], (1140, 390)),
            Edge("c1_sd",   "ui_web",  "JSON/CSV",  False, "#000000", [(1160, 472), (1160, 434), (1282, 434)], (1245, 450)),
            Edge("c1_sd",   "ui_oled", "I2C",       False, "#000000", [(1208, 540), (1282, 540)], (1245, 524)),
            Edge("ui_oled", "ui_web",  "Status",    False, "#000000", [(1367, 490), (1367, 440)], (1402, 465)),

            # Purple Power -> Zero-Hardware Battery Estimator -> IDENTICAL target color as Level 2 (Yellow 3,3V + Green Estimasi %)!
            Edge("aux_pwr", "aux_ina", "Model Wh",   False, "#000000", [(876, 723), (944, 723)], (910, 707)),
            Edge("aux_pwr", "c1_buf",  "3,3 V",      False, "#000000", [(756, 686), (756, 586)], (786, 628)),
            Edge("aux_ina", "ui_oled", "Estimasi %", False, "#000000", [(1074, 686), (1074, 628), (1367, 628), (1367, 574)], (1230, 628)),

            # Green -> Blue Sistem Pusat Web & Local Split (HP/Laptop + OLED, 100% ZERO crossings!)
            Edge("ui_web",    "srv3_db",   "Kirim JSON", False, "#000000", [(1452, 281), (1564, 281)], (1508, 265)),
            Edge("srv3_db",   "srv3_ui",   "",           False, "#000000", [(1685, 338), (1685, 376)]),
            # Outer nested L: Wi-Fi (x=1528, y=618, x=1768) | Inner nested L: Kueri (x=1724, y=636, x=1512)
            Edge("ui_web",    "loc3_usr",  "Wi-Fi",      False, "#000000", [(1452, 360), (1528, 360), (1528, 618), (1768, 618), (1768, 682)], (1492, 344)),
            Edge("loc3_usr",  "ui_web",    "Kueri",      False, "#000000", [(1724, 682), (1724, 636), (1512, 636), (1512, 418), (1452, 418)], (1482, 436)),
            Edge("ui_oled",   "loc3_oled", "OLED",       False, "#000000", [(1452, 532), (1492, 532), (1492, 727), (1560, 727)], (1492, 690)),
            Edge("loc3_oled", "loc3_usr",  "",           False, "#000000", [(1676, 727), (1692, 727)]),

            # 5 Exact External Output Arrows (identical y positions to Level 0, 1, 2!)
            Edge("srv3_db",  "", OUT_1, False, "#000000", [(1806, 264), (2216, 264)], (1856, 250), True, True, False, "start"),
            Edge("srv3_ui",  "", OUT_2, False, "#000000", [(1806, 398), (2216, 398)], (1856, 384), True, True, False, "start"),
            Edge("srv3_ui",  "", OUT_3, False, "#000000", [(1806, 466), (2216, 466)], (1856, 452), True, True, False, "start"),
            Edge("srv3_ui",  "", OUT_4, False, "#000000", [(1806, 532), (2216, 532)], (1856, 518), True, True, False, "start"),
            Edge("loc3_usr", "", OUT_5, False, "#000000", [(1808, 716), (2216, 716)], (1856, 702), True, True, False, "start"),
        ],
    )
    diagrams.append(d1d)

    # =========================================================================
    # DIAGRAM 2: Plain-Indonesian SMA-Readable ISO Flowchart (2480 x 1860)
    # - 1 clear plain-Indonesian sentence per box (ZERO subtitles, ZERO "/")
    # - Exact reference colors + solid black borders, text & arrows (#000000)
    # - ZERO merged arrows, ZERO dotted lines, ZERO connector letters
    # - Conditional "Apakah mikroprosesor masih hidup dan terus mengukur?"
    #   clearly explains loop vs safe stop ("Selesai")!
    # =========================================================================
    d2 = DiagramSpec(
        slug="02_flowchart_e2e",
        page_name="02_Flowchart_E2E",
        title="02. Flowchart Utama (Alur Sistem End-to-End): Cara Kerja Perangkat SONOMETRI",
        takeaway="Alur kerja lengkap dari Mulai sampai Selesai dengan bahasa sederhana tanpa garis putus-putus dan tanpa panah bergabung; rincian 3 sub-fungsi tersedia di halaman 02b, 02c, dan 02d.",
        width=2480,
        height=1860,
        legend_note="Semua panah hitam solid dan terpisah | 3 kotak Predefined Process (garis ganda kiri-kanan) dirinci penuh pada diagram 02b, 02c, dan 02d | 25 ID cocok verbatim dengan kode C++",
        boxes=[
            # 3 Clean Swimlane Containers (exact reference outer tints, solid black border)
            Box("lane_boot", 28, 108, 608, 536, "1. Menyalakan dan Menyiapkan Perangkat", "", "purple", "group", False),
            Box("lane_acq",  698, 108, 840, 1624, "2. Mengukur dan Menghitung Kebisingan (Core 0)", "", "orange", "group", False),
            Box("lane_sto",  1596, 108, 856, 1624, "3. Menyimpan Data, Layar, dan Berhenti Aman (Core 1)", "", "yellow", "group", False),

            # ==================== COLUMN 1: BOOT (cx = 332) ====================
            Box("start", 222, 164, 220, 52, "Mulai", "", "gray", "oval"),
            Box("b1", 66, 252, 532, 64, "BOOT-001: Nyalakan perangkat dan periksa jalur pin", "", "purple", "prep"),
            Box("b2", 66, 352, 532, 64, "BOOT-002: Muat pengaturan mikrofon dan nomor urut dari memori tetap", "", "purple", "prep"),
            Box("b3", 66, 452, 532, 64, "BOOT-003: Buka memori internal tanpa menghapus data lama", "", "purple", "prep"),
            Box("b4", 66, 552, 532, 64, "BOOT-004: Aktifkan mikrofon 48 kHz, kamera, dan Wi-Fi lokal", "", "purple", "prep"),

            # ==================== COLUMN 2: ACQ & DSP (cx = 1040) ====================
            Box("a1", 765, 236, 550, 62, "ACQ-001: Sampling suara I2S 48 kHz dari mikrofon dan pilih saluran aktif", "", "orange", "io"),
            Box("dec_gap", 790, 326, 300, 92, "Apakah data suara terpotong atau terlambat?", "", "blue", "diamond"),
            Box("a3", 1126, 338, 290, 68, "ACQ-003: Tandai data suara terpotong atau terlambat", "", "red", "process"),
            Box("d1", 760, 452, 560, 58, "DSP-001: Ubah data suara 24-bit menjadi angka skala penuh dan cek suara pecah", "", "yellow", "process"),
            Box("d2", 760, 536, 560, 68, "DSP-002: Terapkan DC Blocker dan HPF 14 Hz, ubah ke Pascal dengan offset kalibrasi dB, lalu terapkan Filter Bobot A IEC 61672-1 dan jalur Z", "", "yellow", "process"),
            Box("a2", 760, 628, 560, 56, "ACQ-002: Kumpulkan hasil sampling per blok 125 milidetik (6.000 sampel)", "", "orange", "process"),
            Box("dec_6k", 880, 710, 320, 88, "Apakah sampel sudah cukup 6.000?", "", "blue", "diamond"),
            Box("d3", 760, 830, 560, 60, "DSP-003: Hitung energi blok 125 milidetik dan simpan trace sementara di RAM", "", "yellow", "process"),
            Box("dec_80", 880, 916, 320, 88, "Apakah sudah terkumpul 80 blok?", "", "blue", "diamond"),
            Box("d4", 760, 1036, 560, 58, "DSP-004: Gabungkan energi 80 blok menjadi LAeq dan LZeq 10 detik (IEC 61672-1)", "", "yellow", "process"),
            Box("d5", 760, 1120, 560, 60, "DSP-005: Hitung frekuensi suara paling kuat dari spektrum FFT 4096 titik selama 10 detik", "", "yellow", "predef"),
            Box("d6", 760, 1206, 560, 56, "DSP-006: Tentukan status validasi data 10 detik lengkap atau sebagian", "", "yellow", "process"),
            Box("s1", 760, 1290, 560, 60, "STO-001: Kirim data kebisingan 10 detik ke buffer tunggu penyimpanan", "", "yellow", "io"),
            Box("dec_qfull", 800, 1380, 280, 88, "Apakah buffer tunggu penyimpanan penuh?", "", "blue", "diamond"),
            Box("e1", 1114, 1388, 304, 72, "ERR-001: Tandai buffer tunggu penuh tanpa menghentikan proses sampling suara", "", "red", "process"),

            # ==================== COLUMN 3: STORAGE, UI & SELESAI (cx = 1970) ====================
            Box("io_deq", 1695, 236, 550, 60, "Ambil data kebisingan 10 detik dari buffer tunggu (Waiting Buffer)", "", "yellow", "io"),
            Box("dec_60", 1795, 324, 350, 92, "Apakah sudah 60 data atau diminta simpan segera?", "", "blue", "diamond"),
            Box("s2", 1690, 448, 560, 58, "STO-002: Kemas 60 data kebisingan menjadi satu paket biner", "", "yellow", "predef"),
            Box("s3", 1690, 534, 560, 62, "STO-003: Simpan paket data ke memori internal untuk riwayat 62 hari", "", "yellow", "disk"),
            Box("s5", 1690, 626, 560, 62, "STO-005: Baca ulang paket data untuk memastikan tidak rusak", "", "yellow", "disk"),
            Box("dec_sd", 1805, 774, 330, 90, "Apakah kartu microSD terpasang dan masih muat?", "", "blue", "diamond"),
            Box("s4", 1618, 900, 336, 72, "STO-004: Salin paket data baru ke kartu microSD tanpa menggandakan", "", "yellow", "disk"),
            Box("s6", 1618, 1000, 336, 72, "STO-006: Catat nomor data terakhir yang sudah tersalin ke kartu microSD", "", "green", "disk"),
            Box("e2", 1986, 900, 336, 72, "ERR-002: Pertahankan data di memori internal saat kartu microSD bermasalah", "", "red", "process"),
            Box("e3", 1986, 1000, 336, 72, "ERR-003: Coba sambung ulang dan salin data tertunda saat kartu microSD pulih", "", "red", "predef"),
            Box("ui1", 1690, 1126, 560, 62, "UI-001: Tampilkan hasil ukur dan kondisi memori di layar OLED", "", "green", "display"),
            Box("ui2", 1690, 1216, 560, 60, "UI-002: Verifikasi login web lokal lalu kirim laporan CSV ke HP atau laptop", "", "green", "io"),
            Box("doc_csv", 1775, 1304, 390, 56, "Laporan Data Kebisingan CSV", "", "green", "document"),
            Box("dec_alive", 1790, 1388, 360, 96, "Apakah mikroprosesor masih hidup dan terus mengukur?", "", "blue", "diamond"),
            Box("ui3", 1690, 1516, 560, 58, "UI-003: Simpan sisa data terakhir dengan aman sebelum berhenti", "", "purple", "process"),
            Box("stop", 1860, 1606, 220, 52, "Selesai", "", "gray", "oval"),
        ],
        edges=[
            # ALL ARROWS SOLID BLACK (#000000), ALL COMPLETELY SEPARATE!
            # Column 1 Boot -> vertical entry arrow above ACQ-001 (1040, 146..236)
            Edge("start", "b1", "", False, "#000000", [(332, 216), (332, 252)]),
            Edge("b1", "b2", "", False, "#000000", [(332, 316), (332, 352)]),
            Edge("b2", "b3", "", False, "#000000", [(332, 416), (332, 452)]),
            Edge("b3", "b4", "", False, "#000000", [(332, 516), (332, 552)]),
            Edge("b4", "a1", "", False, "#000000", [(332, 616), (332, 660), (668, 660), (668, 146), (1040, 146), (1040, 236)]),

            # Column 2 Acq & DSP — 4 SEPARATE PARALLEL LOOP TRACKS!
            Edge("a1", "dec_gap", "", False, "#000000", [(940, 298), (940, 326)]),
            Edge("dec_gap", "a3", "Iya", False, "#000000", [(1090, 372), (1126, 372)], (1108, 356)),
            Edge("dec_gap", "d1", "Tidak", False, "#000000", [(940, 418), (940, 452)], (904, 434)),
            Edge("a3", "d1", "", False, "#000000", [(1271, 406), (1271, 434), (940, 434)], None, True, True),

            Edge("d1", "d2", "", False, "#000000", [(1040, 510), (1040, 536)]),
            Edge("d2", "a2", "", False, "#000000", [(1040, 604), (1040, 628)]),
            Edge("a2", "dec_6k", "", False, "#000000", [(1040, 684), (1040, 710)]),
            Edge("dec_6k", "d3", "Iya", False, "#000000", [(1040, 798), (1040, 830)], (1064, 812)),
            # LOOP TRACK #1 (x=1442 -> y=200 -> arrow above ACQ-001)
            Edge("dec_6k", "a1", "Tidak", False, "#000000", [(1200, 754), (1442, 754), (1442, 200), (1040, 200)], (1320, 738), True, True),

            Edge("d3", "dec_80", "", False, "#000000", [(1040, 890), (1040, 916)]),
            Edge("dec_80", "d4", "Iya", False, "#000000", [(1040, 1004), (1040, 1036)], (1064, 1018)),
            # LOOP TRACK #2 (x=1474 -> y=182 -> arrow above ACQ-001)
            Edge("dec_80", "a1", "Tidak", False, "#000000", [(1200, 960), (1474, 960), (1474, 182), (1040, 182)], (1336, 944), True, True),

            Edge("d4", "d5", "", False, "#000000", [(1040, 1094), (1040, 1120)]),
            Edge("d5", "d6", "", False, "#000000", [(1040, 1180), (1040, 1206)]),
            Edge("d6", "s1", "", False, "#000000", [(1040, 1262), (1040, 1290)]),
            Edge("s1", "dec_qfull", "", False, "#000000", [(940, 1350), (940, 1380)]),
            Edge("dec_qfull", "e1", "Iya", False, "#000000", [(1080, 1424), (1114, 1424)], (1097, 1408)),
            # LOOP TRACK #3 (x=1506 -> y=164 -> arrow above ACQ-001)
            Edge("e1", "a1", "", False, "#000000", [(1418, 1424), (1506, 1424), (1506, 164), (1040, 164)], None, True, True),
            # dec_qfull (Tidak) -> corridor x=1566 up to Column 3 top
            Edge("dec_qfull", "io_deq", "Tidak", False, "#000000", [(940, 1468), (940, 1532), (1566, 1532), (1566, 146), (1970, 146), (1970, 236)], (976, 1496)),

            # Column 3 Storage, Recovery, UI & Conditional Microprocessor Alive Check!
            Edge("io_deq", "dec_60", "", False, "#000000", [(1970, 296), (1970, 324)]),
            Edge("dec_60", "s2", "Iya", False, "#000000", [(1970, 416), (1970, 448)], (1994, 430)),
            Edge("dec_60", "dec_sd", "Tidak", False, "#000000", [(2145, 370), (2374, 370), (2374, 734), (1970, 734)], (2260, 354), True, True),

            Edge("s2", "s3", "", False, "#000000", [(1970, 506), (1970, 534)]),
            Edge("s3", "s5", "", False, "#000000", [(1970, 596), (1970, 626)]),
            Edge("s5", "dec_sd", "", False, "#000000", [(1970, 688), (1970, 774)]),
            Edge("dec_sd", "s4", "Iya", False, "#000000", [(1805, 819), (1786, 819), (1786, 900)], (1758, 856)),
            Edge("s4", "s6", "", False, "#000000", [(1786, 972), (1786, 1000)]),
            Edge("dec_sd", "e2", "Tidak", False, "#000000", [(2135, 819), (2154, 819), (2154, 900)], (2188, 856)),
            Edge("e2", "e3", "", False, "#000000", [(2154, 972), (2154, 1000)]),

            # Two completely separate parallel arrows into UI-001
            Edge("s6", "ui1", "", False, "#000000", [(1786, 1072), (1786, 1126)]),
            Edge("e3", "ui1", "", False, "#000000", [(2154, 1072), (2154, 1126)]),

            Edge("ui1", "ui2", "", False, "#000000", [(1970, 1188), (1970, 1216)]),
            Edge("ui2", "doc_csv", "", False, "#000000", [(1970, 1276), (1970, 1304)]),
            Edge("doc_csv", "dec_alive", "", False, "#000000", [(1970, 1360), (1970, 1388)]),

            # Conditional: Apakah mikroprosesor masih hidup dan terus mengukur?
            # IYA -> LOOP TRACK #4 kembali ke panah sebelum ACQ-001 (x=724 -> y=218)
            Edge("dec_alive", "a1", "Iya", False, "#000000", [(2150, 1436), (2416, 1436), (2416, 1756), (724, 1756), (724, 218), (1040, 218)], (2282, 1420), True, True),
            # TIDAK -> Simpan sisa data terakhir -> Selesai
            Edge("dec_alive", "ui3", "Tidak", False, "#000000", [(1970, 1484), (1970, 1516)], (2004, 1498)),
            Edge("ui3", "stop", "", False, "#000000", [(1970, 1574), (1970, 1606)]),
        ],
    )
    diagrams.append(d2)

    # =========================================================================
    # DIAGRAM 2b: Sub-Fungsi DSP-005 (extractDominantHz10s) — Mulai s.d. Selesai
    # =========================================================================
    d2b = DiagramSpec(
        slug="02b_sub_dsp005_fft",
        page_name="02b_Sub_DSP005_FFT",
        title="02b. Flowchart Sub-Fungsi DSP-005: Hitung Frekuensi Suara Paling Kuat",
        takeaway="Rincian langkah di dalam fungsi extractDominantHz10s() dari Mulai sampai Selesai untuk membedakan nada dominan dari suara acak.",
        width=1320,
        height=1240,
        legend_note="Rincian sub-program kotak DSP-005 pada Flowchart Utama | Semua panah hitam solid terpisah tanpa penggabungan garis",
        boxes=[
            Box("grp_f1", 40, 112, 1240, 1044, "Sub-Fungsi DSP-005: Hitung Frekuensi Suara Paling Kuat (extractDominantHz10s)", "", "yellow", "group", False),
            Box("f1_start", 540, 166, 240, 52, "Mulai", "", "gray", "oval"),
            Box("f1_in", 350, 254, 620, 62, "Terima kumpulan energi spektrum suara selama 10 detik", "", "orange", "io"),
            Box("f1_avg", 350, 352, 620, 60, "Hitung nilai rata-rata energi di setiap titik frekuensi", "", "yellow", "process"),
            Box("f1_aw", 350, 448, 620, 60, "Terapkan bobot pendengaran A lalu cari titik energi tertinggi", "", "yellow", "process"),
            Box("f1_med", 350, 544, 620, 60, "Hitung nilai tengah kebisingan latar dan kekuatan puncak suara", "", "yellow", "process"),
            Box("f1_dec", 450, 638, 420, 106, "Apakah puncak suara cukup menonjol di atas kebisingan latar?", "", "blue", "diamond"),
            Box("f1_yes", 120, 796, 480, 66, "Perhalus letak frekuensi puncak dengan rumus parabolik tiga titik", "", "yellow", "process"),
            Box("f1_no", 720, 796, 480, 66, "Tetapkan hasil frekuensi dominan sebagai tidak diketahui", "", "red", "process"),
            Box("f1_out", 350, 926, 620, 62, "Kirim hasil frekuensi dominan ke rekaman kebisingan 10 detik", "", "green", "io"),
            Box("f1_end", 540, 1032, 240, 52, "Selesai", "", "gray", "oval"),
        ],
        edges=[
            Edge("f1_start", "f1_in", "", False, "#000000", [(660, 218), (660, 254)]),
            Edge("f1_in", "f1_avg", "", False, "#000000", [(660, 316), (660, 352)]),
            Edge("f1_avg", "f1_aw", "", False, "#000000", [(660, 412), (660, 448)]),
            Edge("f1_aw", "f1_med", "", False, "#000000", [(660, 508), (660, 544)]),
            Edge("f1_med", "f1_dec", "", False, "#000000", [(660, 604), (660, 638)]),
            Edge("f1_dec", "f1_yes", "Iya", False, "#000000", [(450, 691), (360, 691), (360, 796)], (396, 675)),
            Edge("f1_dec", "f1_no", "Tidak", False, "#000000", [(870, 691), (960, 691), (960, 796)], (924, 675)),
            # Two completely separate parallel arrows entering f1_out
            Edge("f1_yes", "f1_out", "", False, "#000000", [(470, 862), (470, 926)]),
            Edge("f1_no", "f1_out", "", False, "#000000", [(850, 862), (850, 926)]),
            Edge("f1_out", "f1_end", "", False, "#000000", [(660, 988), (660, 1032)]),
        ],
    )
    diagrams.append(d2b)

    # =========================================================================
    # DIAGRAM 2c: Sub-Fungsi STO-002 (encodeChunk) — Mulai s.d. Selesai
    # =========================================================================
    d2c = DiagramSpec(
        slug="02c_sub_sto002_kemas",
        page_name="02c_Sub_STO002_Kemas",
        title="02c. Flowchart Sub-Fungsi STO-002: Kemas 60 Data Menjadi Paket Biner",
        takeaway="Rincian langkah di dalam fungsi encodeChunk() dari Mulai sampai Selesai untuk menyusun paket data kompak 14 byte beserta kode cek keutuhan.",
        width=1360,
        height=1240,
        legend_note="Rincian sub-program kotak STO-002 pada Flowchart Utama | Semua panah hitam solid terpisah tanpa penggabungan garis",
        boxes=[
            Box("grp_f2", 40, 112, 1280, 1044, "Sub-Fungsi STO-002: Kemas Paket Data Biner (encodeChunk)", "", "yellow", "group", False),
            Box("f2_start", 440, 166, 240, 52, "Mulai", "", "gray", "oval"),
            Box("f2_in", 250, 254, 620, 62, "Terima informasi sesi dan daftar data kebisingan dari RAM", "", "orange", "io"),
            Box("f2_dec", 330, 348, 460, 116, "Apakah jumlah data antara 1 sampai 60 dan ruang muat?", "", "blue", "diamond"),
            Box("f2_fail", 870, 374, 410, 64, "Kirim tanda gagal pengemasan bernilai nol", "", "red", "io"),
            Box("f2_hdr", 250, 502, 620, 60, "Tulis tanda SNM1, versi format, identitas alat, dan nomor data awal", "", "yellow", "process"),
            Box("f2_rec", 250, 600, 620, 60, "Ubah setiap data kebisingan menjadi susunan 14 byte berurutan", "", "yellow", "process"),
            Box("f2_crc", 250, 698, 620, 60, "Hitung kode pemeriksaan keutuhan data dan tempel di akhir paket", "", "yellow", "process"),
            Box("f2_out", 250, 796, 620, 62, "Kirim paket biner siap simpan beserta panjang total byte", "", "green", "io"),
            Box("f2_end", 440, 956, 240, 52, "Selesai", "", "gray", "oval"),
        ],
        edges=[
            Edge("f2_start", "f2_in", "", False, "#000000", [(560, 218), (560, 254)]),
            Edge("f2_in", "f2_dec", "", False, "#000000", [(560, 316), (560, 352)]),
            Edge("f2_dec", "f2_fail", "Tidak", False, "#000000", [(790, 406), (870, 406)], (830, 390)),
            Edge("f2_dec", "f2_hdr", "Iya", False, "#000000", [(560, 464), (560, 502)], (584, 480)),
            Edge("f2_hdr", "f2_rec", "", False, "#000000", [(560, 562), (560, 600)]),
            Edge("f2_rec", "f2_crc", "", False, "#000000", [(560, 660), (560, 698)]),
            Edge("f2_crc", "f2_out", "", False, "#000000", [(560, 758), (560, 796)]),
            # Separate arrow from f2_out -> f2_end top, and separate arrow from f2_fail -> f2_end right!
            Edge("f2_out", "f2_end", "", False, "#000000", [(560, 858), (560, 956)]),
            Edge("f2_fail", "f2_end", "", False, "#000000", [(1065, 436), (1065, 982), (680, 982)]),
        ],
    )
    diagrams.append(d2c)

    # =========================================================================
    # DIAGRAM 2d: Sub-Fungsi ERR-003 (serviceSdMirror) — Mulai s.d. Selesai
    # =========================================================================
    d2d = DiagramSpec(
        slug="02d_sub_err003_sd_pulih",
        page_name="02d_Sub_ERR003_SD_Pulih",
        title="02d. Flowchart Sub-Fungsi ERR-003: Pulihkan dan Salin Data ke Kartu microSD",
        takeaway="Rincian langkah di dalam fungsi serviceSdMirror() dari Mulai sampai Selesai untuk menyambung ulang kartu microSD dan menyalin data tertunda tanpa menggandakan.",
        width=1680,
        height=1540,
        legend_note="Rincian sub-program kotak ERR-003 pada Flowchart Utama | Semua panah hitam solid terpisah tanpa penggabungan garis",
        boxes=[
            Box("grp_f3", 36, 110, 1608, 1344, "Sub-Fungsi ERR-003: Pemulihan dan Penyalinan Tertunda ke Kartu microSD (serviceSdMirror)", "", "yellow", "group", False),
            Box("f3_start", 540, 162, 240, 52, "Mulai", "", "gray", "oval"),
            Box("f3_cnt", 360, 246, 600, 58, "Hitung jumlah paket data yang belum tersalin ke kartu microSD", "", "yellow", "process"),
            Box("f3_dec_pend", 460, 336, 400, 96, "Apakah masih ada paket data yang belum tersalin?", "", "blue", "diamond"),
            Box("f3_dec_ok", 460, 470, 400, 96, "Apakah kartu microSD terpasang dan masih muat?", "", "blue", "diamond"),

            # Right recovery check branch when SD is not ready
            Box("f3_dec_wait", 960, 470, 360, 96, "Apakah waktu tunggu 5 detik sudah lewat?", "", "blue", "diamond"),
            Box("f3_mount", 930, 610, 420, 66, "Coba hubungkan ulang kartu microSD tanpa menghapus isi kartu", "", "purple", "disk"),
            Box("f3_dec_m_ok", 960, 712, 360, 96, "Apakah kartu microSD berhasil terhubung?", "", "blue", "diamond"),

            # Main copy loop (left column cx = 660, clean 80 px gap before right branch!)
            Box("f3_read", 400, 728, 500, 64, "Baca satu paket data tertunda dari memori internal", "", "yellow", "disk"),
            Box("f3_write", 400, 828, 500, 66, "Salin paket data ke kartu microSD lalu baca ulang keutuhannya", "", "yellow", "disk"),
            Box("f3_dec_ver", 460, 926, 400, 96, "Apakah salinan di kartu microSD cocok dan utuh?", "", "blue", "diamond"),
            Box("f3_err", 930, 942, 420, 66, "Tandai kartu microSD bermasalah dan jaga memori internal aman", "", "red", "process"),
            Box("f3_nvs", 400, 1062, 500, 64, "Catat nomor data terakhir tersalin ke memori tetap", "", "green", "disk"),
            Box("f3_dec_batch", 450, 1160, 420, 98, "Apakah masih ada sisa paket dalam batas 4 paket siklus ini?", "", "blue", "diamond"),
            Box("f3_end", 540, 1344, 240, 52, "Selesai", "", "gray", "oval"),
        ],
        edges=[
            Edge("f3_start", "f3_cnt", "", False, "#000000", [(660, 214), (660, 246)]),
            Edge("f3_cnt", "f3_dec_pend", "", False, "#000000", [(660, 304), (660, 336)]),
            # Separate far-right exit #1: no pending chunks -> Selesai
            Edge("f3_dec_pend", "f3_end", "Tidak", False, "#000000", [(860, 384), (1592, 384), (1592, 1418), (660, 1418), (660, 1396)], (1220, 368)),
            Edge("f3_dec_pend", "f3_dec_ok", "Iya", False, "#000000", [(660, 432), (660, 470)], (684, 449)),

            # SD already ready -> straight down to read pending chunk (y=566..728)
            Edge("f3_dec_ok", "f3_read", "Iya", False, "#000000", [(660, 566), (660, 728)], (684, 622)),
            # SD not ready -> check 5 s wait
            Edge("f3_dec_ok", "f3_dec_wait", "Tidak", False, "#000000", [(860, 518), (960, 518)], (910, 502)),
            # Separate exit #2: 5 s not elapsed -> right corridor x=1554 -> Selesai
            Edge("f3_dec_wait", "f3_end", "Tidak", False, "#000000", [(1320, 518), (1554, 518), (1554, 1384), (780, 1384)], (1436, 502)),
            Edge("f3_dec_wait", "f3_mount", "Iya", False, "#000000", [(1140, 566), (1140, 610)], (1164, 586)),
            Edge("f3_mount", "f3_dec_m_ok", "", False, "#000000", [(1140, 676), (1140, 712)]),
            # Separate exit #3: remount failed -> corridor x=1516 -> Selesai
            Edge("f3_dec_m_ok", "f3_end", "Tidak", False, "#000000", [(1320, 760), (1516, 760), (1516, 1370), (780, 1370)], (1418, 744)),
            # Remount succeeded -> clean corridor x=924 (clear of f3_read x=900) into arrow above f3_read at (660, 690)!
            Edge("f3_dec_m_ok", "f3_read", "Iya", False, "#000000", [(960, 760), (924, 760), (924, 690), (660, 690)], (938, 742), True, True),

            # Copy & verify steps
            Edge("f3_read", "f3_write", "", False, "#000000", [(660, 792), (660, 828)]),
            Edge("f3_write", "f3_dec_ver", "", False, "#000000", [(660, 894), (660, 926)]),
            Edge("f3_dec_ver", "f3_err", "Tidak", False, "#000000", [(860, 974), (930, 974)], (895, 958)),
            # Separate exit #4: verify fail -> corridor x=1476 -> Selesai
            Edge("f3_err", "f3_end", "", False, "#000000", [(1350, 974), (1476, 974), (1476, 1356), (780, 1356)]),
            Edge("f3_dec_ver", "f3_nvs", "Iya", False, "#000000", [(660, 1022), (660, 1062)], (684, 1040)),
            Edge("f3_nvs", "f3_dec_batch", "", False, "#000000", [(660, 1126), (660, 1160)]),
            # Batch loop: Iya -> clean left track x=220 pointing INTO vertical arrow above f3_read at (660, 672)!
            Edge("f3_dec_batch", "f3_read", "Iya", False, "#000000", [(450, 1209), (220, 1209), (220, 672), (660, 672)], (334, 1193), True, True),
            # Batch done -> straight down into Selesai top
            Edge("f3_dec_batch", "f3_end", "Tidak", False, "#000000", [(660, 1258), (660, 1344)], (696, 1296)),
        ],
    )
    diagrams.append(d2d)

    # =========================================================================
    # DIAGRAM 3: Alur Flowchart DSP (Explicit Mulai & Selesai, ZERO Overlaps!)
    # =========================================================================
    d3 = DiagramSpec(
        slug="03_dsp_pipeline",
        page_name="03_DSP_Pipeline",
        title="03. Flowchart Alur Pengolahan Sinyal Suara 48 kHz Menjadi LAeq, LZeq, dan Frekuensi Dominan",
        takeaway="Tekanan suara A dan Z dijumlahkan energinya selama 10 detik dari 80 blok 125 milidetik tanpa menyimpan audio mentah atau pita oktaf.",
        width=1780,
        height=920,
        boxes=[
            Box("d3_start", 32, 168, 118, 56, "Mulai", "", "gray", "oval", False),
            Box("n0", 190, 150, 194, 92, "Data Suara Mikrofon I2S 48 kHz", "", "orange", "io", False),
            Box("n1", 456, 150, 196, 92, "Ambil 24-Bit dan Ubah ke Skala Penuh", "", "orange", "process", False),
            Box("n2", 724, 150, 210, 92, "Terapkan DC Blocker dan Filter Lolos Atas 14 Hz", "", "yellow", "process", False),
            Box("n3", 1006, 150, 200, 92, "Terapkan Konstanta dan Offset Kalibrasi dB ke Pascal", "", "yellow", "process", False),

            Box("nz", 1278, 150, 186, 92, "Jumlahkan Energi Blok Z 125 Milidetik", "", "yellow", "process", False),
            Box("nz10", 1532, 150, 196, 92, "Hitung LZeq 10 Detik dalam Satuan dBZ", "", "green", "io", False),

            Box("na_flt", 1006, 336, 200, 92, "Lewatkan Filter Pembobotan A Standar IEC 61672-1", "", "yellow", "process", False),
            Box("na", 1278, 336, 186, 92, "Jumlahkan Energi Blok A 125 Milidetik", "", "yellow", "process", False),
            Box("na10", 1532, 336, 196, 92, "Hitung LAeq 10 Detik dalam Satuan dBA", "", "green", "io", False),

            Box("fft1", 32, 520, 224, 92, "Ambil 4.096 Sampel dengan Jendela Hann", "", "yellow", "process", False),
            Box("fft2", 332, 520, 232, 92, "Hitung FFT dan Rata-Rata Spektrum 10 Detik", "", "yellow", "predef", False),
            Box("fft3", 644, 520, 232, 92, "Uji Apakah Puncak Nada Menonjol di Atas Latar", "", "yellow", "process", False),
            Box("dom", 954, 520, 344, 92, "Keluaran Frekuensi Dominan dalam Hz atau Tidak Diketahui", "", "green", "io", False),

            Box("d3_end", 1532, 538, 196, 56, "Selesai", "", "gray", "oval", False),

            Box("note_no_oct", 32, 688, 1696, 102, "Aturan Kontrak Data dan Kalibrasi: Offset kalibrasi baseline dB diterapkan sebelum pembobotan (L_hasil = L_mentah + offset dB). Trace 125 milidetik hanya di RAM 30 detik, sedangkan audio mentah dan pita sepertiga oktaf tidak disimpan permanen.", "", "pink", "rect", False),
        ],
        edges=[
            Edge("d3_start", "n0", "", False, "#000000", [(150, 196), (190, 196)]),
            Edge("n0", "n1", "r[n] int32", False, "#000000", [(384, 196), (456, 196)], (420, 178)),
            Edge("n1", "n2", "x[n] FS", False, "#000000", [(652, 196), (724, 196)], (688, 178)),
            Edge("n2", "n3", "x_h[n]", False, "#000000", [(934, 196), (1006, 196)], (970, 178)),
            # Branch 1: Z-path (straight right)
            Edge("n3", "nz", "p_z (Pa)", False, "#000000", [(1206, 196), (1278, 196)], (1242, 178)),
            Edge("nz", "nz10", "80 blok", False, "#000000", [(1464, 196), (1532, 196)], (1498, 178)),
            # Branch 2: IEC A-weighting path (straight down on right side of n3, ZERO overlap with FFT!)
            Edge("n3", "na_flt", "p_z (Pa)", False, "#000000", [(1146, 242), (1146, 336)], (1188, 288)),
            Edge("na_flt", "na", "p_A (Pa)", False, "#000000", [(1206, 382), (1278, 382)], (1242, 364)),
            Edge("na", "na10", "80 blok", False, "#000000", [(1464, 382), (1532, 382)], (1498, 364)),
            # Branch 3: FFT path (cleanly exits left side of n3 bottom, routed via y=292 -> x=144 -> fft1!)
            Edge("n3", "fft1", "p_z (Pa)", False, "#000000", [(1046, 242), (1046, 292), (144, 292), (144, 520)], (590, 276)),
            Edge("fft1", "fft2", "Hann", False, "#000000", [(256, 566), (332, 566)], (294, 548)),
            Edge("fft2", "fft3", "PSD 10 s", False, "#000000", [(564, 566), (644, 566)], (604, 548)),
            Edge("fft3", "dom", "Hz", False, "#000000", [(876, 566), (954, 566)], (915, 548)),
            # 3 separate non-overlapping arrows into Selesai!
            Edge("nz10", "d3_end", "", False, "#000000", [(1728, 196), (1754, 196), (1754, 566), (1728, 566)]),
            Edge("na10", "d3_end", "", False, "#000000", [(1630, 428), (1630, 538)]),
            Edge("dom",  "d3_end", "", False, "#000000", [(1298, 566), (1532, 566)]),
        ],
    )
    diagrams.append(d3)

    # =========================================================================
    # DIAGRAM 4: Flowchart Alur Waktu 48 kHz (Explicit Mulai & Selesai, No Clip!)
    # =========================================================================
    d4 = DiagramSpec(
        slug="04_timing_48khz",
        page_name="04_Timing_48kHz",
        title="04. Flowchart Alur Waktu Sampling 48 kHz, Waiting Buffer, Penyimpanan, dan Data Terpotong",
        takeaway="",
        width=1740,
        height=900,
        boxes=[
            Box("t1", 40, 118, 1660, 84, "Lapisan Sampling 48.000 Sampel per Detik: Setiap 10 milidetik DMA membaca 480 sampel dan 16 blok pertama setelah menyala ditandai masa pemanasan.", "", "orange", "rect", False),
            Box("t_start", 40, 268, 108, 56, "Mulai", "", "gray", "oval", False),
            Box("blk0", 184, 250, 214, 92, "Blok 0: Sampel 0 sampai 5.999 dalam 125 ms", "", "orange", "process"),
            Box("blk1", 458, 250, 214, 92, "Blok 1: Sampel 6.000 sampai 11.999 dalam 125 ms", "", "orange", "process"),
            Box("blkn", 732, 250, 226, 92, "Blok 2 sampai Blok 79: Total 480.000 Sampel", "", "orange", "process"),
            Box("rec10", 1028, 250, 224, 92, "Rekaman 10 Detik Masuk Waiting Buffer", "", "yellow", "io", False),
            Box("commit", 1326, 250, 218, 92, "Tersimpan Tiap 60 Rekaman atau 10 Menit", "", "yellow", "disk", False),
            Box("t_end", 1592, 268, 108, 56, "Selesai", "", "gray", "oval", False),

            Box("t_clk", 40, 412, 810, 154, "Aturan Penanda Waktu: Sebelum jam terhubung ke NTP atau RTC, perangkat memakai waktu nyala monotonik dan tidak pernah menulis jam UTC palsu. Saat jam tersinkron, nomor urut data tetap naik tanpa duplikat.", "", "purple", "rect", False),
            Box("t_gap", 890, 412, 810, 154, "Contoh Saat Data Terpotong: Jika perekaman berhenti pada 3,5 detik atau 168.000 sampel, rekaman ditandai SEBAGIAN dan TERPOTONG lalu dihitung dari 168.000 sampel nyata tanpa mengisi angka nol palsu.", "", "red", "rect", False),

            Box("t_10m", 40, 614, 1660, 168, "Tolok Ukur Uji 10 Menit Ideal pada 48 kHz: Menghasilkan tepat 4.800 blok 125 milidetik, 60 rekaman 10 detik sebesar 1 paket biner penuh 884 byte, dan 28.800.000 sampel yang cocok identik di memori internal, kartu microSD, dan ekspor CSV.", "", "yellow", "rect", False),
        ],
        edges=[
            Edge("t_start", "blk0", "", False, "#000000", [(148, 296), (184, 296)]),
            Edge("blk0", "blk1", "6.000", False, "#000000", [(398, 296), (458, 296)], (428, 278)),
            Edge("blk1", "blkn", "6.000", False, "#000000", [(672, 296), (732, 296)], (702, 278)),
            Edge("blkn", "rec10", "80 blok", False, "#000000", [(958, 296), (1028, 296)], (993, 278)),
            Edge("rec10", "commit", "Simpan", False, "#000000", [(1252, 296), (1328, 296)], (1288, 278)),
            # Anchor directly onto concave right waist of disk shape (x = 1326 + 218 - 14 = 1530) -> ZERO gap!
            Edge("commit", "t_end", "", False, "#000000", [(1530, 296), (1592, 296)]),
        ],
    )
    diagrams.append(d4)

    # =========================================================================
    # DIAGRAM 5: Wiring & 3 Profil Mikrofon (Single Clear Title per Box!)
    # =========================================================================
    d5 = DiagramSpec(
        slug="05_wiring_mic_modes",
        page_name="05_Wiring_Mic_Modes",
        title="05. Block Diagram Pengkabelan (Datapath Hardware): Pinout GPIO40 ke GPIO42 dan Tiga Mode Mikrofon",
        takeaway="Satu rancangan kepala diferensial melayani kabel 1 meter dan 10 meter tanpa ESP32 kedua; pin SCK dipindah ke GPIO42 hanya jika slot microSD diaktifkan.",
        boxes=[
            Box("conf_a", 32, 118, 444, 128, "Profil A Tanpa microSD (Baseline Teruji): SCK di GPIO40, WS di GPIO41, SD di GPIO1 dengan resistor tarik-turun 100 kOhm, slot microSD wajib kosong.", "", "green", "rect", False),
            Box("conf_b", 560, 118, 492, 128, "Profil B Dengan microSD (Provisional): Pindahkan hanya SCK ke GPIO42 sedangkan WS tetap GPIO41, SD tetap GPIO1, dan microSD memakai CLK 39, CMD 38, D0 40.", "", "yellow", "rect", True),
            Box("conf_c", 1132, 118, 436, 128, "Syarat Wajib Sebelum Menyalakan Profil B: Cek jalur slot SD dan pin 38 baseboard dengan multimeter dalam keadaan mati dan jangan pernah memberi 5 V ke GPIO.", "", "red", "rect", True),

            Box("p0m", 32, 286, 472, 502, "Mode 1: Mikrofon Internal 0 Meter (Kabel Pendek di Dalam Casing)", "", "orange", "group", False),
            Box("p0_esp", 54, 352, 184, 150, "Pin I2S0 ESP32-S3 (SCK 40 atau 42, WS 41, SD 1, 3,3 V, GND)", "", "yellow", "rect"),
            Box("p0_mic", 296, 352, 186, 150, "Mikrofon INMP441 Internal di Balik Membran ePTFE", "", "orange", "rect"),
            Box("p0_note", 54, 540, 428, 220, "Kabel langsung di bawah 10 sentimeter tanpa penguat tambahan, memakai catu 3,3 V stabil dan resistor 100 kOhm di jalur data.", "", "white", "rect"),

            Box("p1m", 534, 286, 506, 502, "Mode 2: Kepala Mikrofon Eksternal 1 Meter (Belum Diuji Fisik)", "", "orange", "group", True),
            Box("p1_node", 556, 352, 192, 158, "Pengirim LVDS Sisi Node untuk BCLK, WS, dan Penerima Data 100 Ohm", "", "yellow", "rect", True),
            Box("p1_head", 826, 352, 192, 158, "Kepala Eksternal 1 Meter (Penerima LVDS, LDO 3,3 V, INMP441)", "", "orange", "rect", True),
            Box("p1_note", 556, 548, 462, 212, "Memakai kabel STP berpelindung 4 pasang dengan 3 pasang sinyal diferensial dan 1 pasang daya 5 V ke regulator 3,3 V lokal di kepala mikrofon.", "", "white", "rect"),

            Box("p10m", 1070, 286, 498, 502, "Mode 3: Kepala Mikrofon Eksternal 10 Meter (Belum Diuji Fisik)", "", "purple", "group", True),
            Box("p10_node", 1092, 352, 188, 158, "Pengirim LVDS Sisi Node pada Clock 3,072 MHz dan Terminasi 100 Ohm", "", "yellow", "rect", True),
            Box("p10_head", 1358, 352, 188, 158, "Kepala Eksternal Sama pada Jarak 10 Meter (Kabel Cat6 Low-Skew)", "", "orange", "rect", True),
            Box("p10_note", 1092, 548, 454, 212, "Waktu tunda bolak-balik 10 meter berkisar 138 sampai 187 nanodetik sehingga wajib diuji osiloskop, pola bit, dan pembanding SLM acuan.", "", "red", "rect", True),
        ],
        edges=[
            Edge("conf_a", "conf_b", "Pindah SCK", True, "#000000", [(476, 182), (560, 182)], (518, 164)),
            Edge("conf_b", "conf_c", "Cek PCB", True, "#000000", [(1052, 182), (1132, 182)], (1092, 164)),
            Edge("p0_esp", "p0_mic", "I2S", False, "#000000", [(238, 427), (296, 427)], (267, 411)),
            Edge("p1_node", "p1_head", "STP 1 m", True, "#000000", [(748, 431), (826, 431)], (787, 413)),
            Edge("p10_node", "p10_head", "STP 10 m", True, "#000000", [(1280, 431), (1358, 431)], (1319, 413)),
        ],
    )
    diagrams.append(d5)

    # =========================================================================
    # DIAGRAM 6: Penyimpanan 62 Hari (Single Clear Title per Box!)
    # =========================================================================
    d6 = DiagramSpec(
        slug="06_storage_recovery",
        page_name="06_Storage_Recovery",
        title="06. Block Diagram Penyimpanan (Datapath Memori 62 Hari): LittleFS, microSD 32 GB, dan Pemulihan Data",
        takeaway="Memori internal LittleFS menjadi sumber penyimpanan utama 62 hari yang diperiksa keutuhannya, sedangkan kartu microSD 32 GB adalah salinan cadangan otomatis tanpa server pusat.",
        boxes=[
            Box("st1", 32, 128, 210, 110, "1. Modul Sampling dan Hitung Data 10 Detik", "", "orange", "rect", False),
            Box("st2", 316, 128, 216, 110, "2. Waiting Buffer RAM Hingga 60 Data", "", "yellow", "rect", False),
            Box("st3", 602, 128, 266, 110, "3. Penyimpanan Primer LittleFS dan Cek CRC32", "", "yellow", "rect", False),
            Box("st4", 938, 128, 270, 110, "4. Salinan Otomatis microSD 32 GB Tanpa Duplikat", "", "yellow", "rect", True),
            Box("st5", 1288, 128, 280, 110, "5. Ekspor File CSV ke HP atau Laptop Pengguna", "", "green", "rect", False),

            Box("cmp_no", 32, 304, 748, 240, "Mode Tanpa microSD (Flash Internal ESP32-S3): Kapasitas bersih LittleFS 8,68 MiB cukup menampung 62 hari (535.680 data = 7,53 MiB) dengan sisa cadangan 1,15 MiB (maksimal 71 hari) memakai paket 14 byte per data.", "", "yellow", "rect", False),

            Box("cmp_sd", 816, 304, 752, 240, "Mode Dengan microSD 32 GB FAT32: LittleFS tetap menjadi sumber tulis pertama agar suara tidak macet; jika kartu dilepas atau penuh, data internal tetap aman lalu otomatis disalin ulang saat kartu pulih.", "", "green", "rect", True),

            Box("recov", 32, 594, 1536, 198, "Aturan Keamanan Data: Memori internal dan microSD dilarang melakukan format otomatis saat gagal baca, batas kehilangan data saat listrik mati mendadak maksimal 59 data di RAM, dan simulasi 536.880 data sudah lulus di komputer (uji rendam fisik 62 hari belum dilakukan).", "", "pink", "rect", False),
        ],
        edges=[
            Edge("st1", "st2", "Waiting", False, "#000000", [(242, 183), (316, 183)], (279, 165)),
            Edge("st2", "st3", "Paket", False, "#000000", [(532, 183), (602, 183)], (567, 165)),
            Edge("st3", "st4", "Salin", True, "#000000", [(868, 183), (938, 183)], (903, 165)),
            Edge("st4", "st5", "Cadangan", True, "#000000", [(1208, 183), (1288, 183)], (1248, 165)),
            Edge("st3", "st5", "Ekspor Langsung dari Memori Internal", False, "#000000", [(735, 238), (735, 272), (1428, 272), (1428, 238)], (1080, 258)),
        ],
    )
    diagrams.append(d6)

    # =========================================================================
    # DIAGRAM 7: Diagram Casing & Daya (Single Clear Title per Box!)
    # =========================================================================
    d7 = DiagramSpec(
        slug="07_casing_power",
        page_name="07_Casing_Power",
        title="07. Block Diagram Mekanik dan Daya (Arsitektur Casing): Potongan Casing Bergasket dan Titik Risiko IP54",
        takeaway="Opsi utama memakai kotak ABS bergasket dan dudukan cetak 3D PETG; IP54 adalah target seluruh rakitan jadi dan belum diuji.",
        boxes=[
            Box("box_out", 36, 118, 968, 672, "Kotak ABS Bergasket Karet EPDM (Ukuran Provisional 158 x 90 x 60 mm)", "", "pink", "group", False),
            Box("lid", 70, 168, 898, 64, "Tutup Kotak dan Karet Gasket Pabrikan (Titik Risiko 1: Baut Penutup Harus Merata)", "", "purple", "rect", False),
            Box("ant", 70, 254, 274, 110, "Ruang Kosong Antena Wi-Fi Bebas Logam dan Baterai", "", "green", "rect", False),
            Box("vent", 372, 254, 286, 110, "Lubang Mikrofon 0 Meter Bermembran Tahan Air ePTFE (Titik Risiko 3)", "", "orange", "rect", True),
            Box("camw", 686, 254, 282, 110, "Jendela Akrilik Kamera OV5640 dan Sealant (Titik Risiko 2)", "", "purple", "rect", True),

            Box("tray", 70, 412, 898, 206, "Dudukan 3D PETG (Provisional 142 x 76 x 14 mm)", "", "yellow", "group", False),
            Box("sr", 96, 466, 178, 128, "Penjepit Penahan Tarikan Kabel Mikrofon", "", "orange", "rect", True),
            Box("bat", 304, 466, 224, 128, "Ruang Powerbank 5 V Dipisah Sekat dan Tali Velcro", "", "purple", "rect"),
            Box("pcb", 602, 466, 340, 128, "Papan ESP32-S3 CAM, OLED 1,3 Inci, dan Akses Kartu microSD", "", "yellow", "rect"),

            Box("gl2", 96, 666, 360, 92, "Cable Gland PG9 untuk Kabel Mikrofon Eksternal (Titik Risiko 5)", "", "orange", "rect", True),
            Box("gl1", 502, 666, 360, 92, "Cable Gland PG7 untuk Kabel Daya 5 V (Titik Risiko 4)", "", "purple", "rect", True),

            Box("pwr_blk", 1040, 118, 526, 310, "Aturan Jalur Daya: Tegangan 3,3 V dijaga tetap di atas 3,10 V saat Wi-Fi, kamera, dan microSD aktif bersamaan; kepala mikrofon eksternal menerima 5 V lalu diturunkan regulator 3,3 V lokal dan tidak pernah memberi 5 V ke GPIO.", "", "purple", "rect", False),
            Box("ip_blk", 1040, 464, 526, 326, "Target IP54 (IEC 60529) Belum Diuji: Label tahan air kotak kosong belum membuktikan alat jadi kedap cipratan. Uji awal hanya memakai tisu kering tanpa elektronik hidup lalu dilanjut uji suara membran ePTFE.", "", "red", "rect", True),
        ],
        edges=[
            Edge("gl2", "sr", "Kabel STP", True, "#000000", [(185, 666), (185, 594)], (242, 642)),
            Edge("gl1", "bat", "5 V", False, "#000000", [(620, 666), (620, 642), (416, 642), (416, 594)], (518, 642)),
            Edge("bat", "pcb", "3,3 V", False, "#000000", [(528, 530), (602, 530)], (565, 512)),
            Edge("vent", "pcb", "Suara", True, "#000000", [(515, 364), (515, 388), (676, 388), (676, 466)], (596, 388)),
            Edge("camw", "pcb", "Lensa", True, "#000000", [(827, 364), (827, 466)], (868, 388)),
        ],
    )
    diagrams.append(d7)

    # =========================================================================
    # DIAGRAM 8: Diagram Verifikasi (Single Clear Title per Box!)
    # =========================================================================
    d8 = DiagramSpec(
        slug="08_verification_matrix",
        page_name="08_Verification_Matrix",
        title="08. Block Diagram Verifikasi (Arsitektur Pengujian): Uji Sinyal Sintetis, Simulasi 62 Hari, dan Uji Fisik",
        takeaway="Uji DSP sintetis dan simulasi penyimpanan 62 hari sudah lulus di komputer, sedangkan uji board fisik 10 menit, kabel 10 meter, dan pembanding SLM acuan belum diuji.",
        boxes=[
            Box("v1", 32, 126, 484, 366, "Pilar 1: Uji Sinyal Sintetis di Komputer (LULUS)", "", "green", "group", False),
            Box("v1_in", 56, 184, 436, 80, "Sinyal Uji Terukur (1 Pa, Nada 1 kHz, 2,5 kHz, 5 kHz, Noise)", "", "orange", "rect"),
            Box("v1_run", 56, 286, 436, 80, "Uji Mandiri C++ Firmware (15 Lulus) dan Python SciPy (15 Lulus)", "", "yellow", "rect"),
            Box("v1_ev", 56, 388, 436, 80, "Bukti Hasil Uji Tersimpan di Folder Evidence", "", "green", "rect", False),

            Box("v2", 558, 126, 484, 366, "Pilar 2: Simulasi Penyimpanan 62 Hari di Komputer (LULUS)", "", "green", "group", False),
            Box("v2_in", 582, 184, 436, 80, "Simulasi 536.880 Data, 4 Kali Restart, dan 800 Gangguan SD", "", "orange", "rect"),
            Box("v2_run", 582, 286, 436, 80, "Skema Paket SNM1 Nyata (7,53 MiB Muat dan Nol Duplikat ID)", "", "yellow", "rect"),
            Box("v2_ev", 582, 388, 436, 80, "Laporan Simulasi 62 Hari (Bukan Uji Rendam Fisik)", "", "green", "rect", False),

            Box("v3", 1084, 126, 484, 366, "Pilar 3: Uji Papan Fisik dan SLM Acuan (BELUM DIUJI)", "", "red", "group", True),
            Box("v3_in", 1108, 184, 436, 80, "Uji 10 Menit (60 Data) pada Mode 0 Meter, 1 Meter, dan 10 Meter", "", "orange", "rect", True),
            Box("v3_run", 1108, 286, 436, 80, "Perbandingan Minimal 3 Ulangan terhadap SLM Acuan Terkalibrasi", "", "purple", "rect", True),
            Box("v3_ev", 1108, 388, 436, 80, "Menunggu Alat SLM Acuan, Kalibrator, dan Uji Fisik Board", "", "red", "rect", True),

            Box("pair", 32, 536, 1536, 256, "Cara Mencocokkan Data yang Sama di Semua Media: Pasangan nomor sesi dan nomor urut data dari memori NVS memastikan data di memori internal, kartu microSD, layar OLED, dan laporan CSV merujuk ke pengukuran 10 detik yang persis sama. Seluruh 25 ID flowchart juga sudah cocok otomatis dengan kode C++.", "", "blue", "rect", False),
        ],
        edges=[
            Edge("v1_in", "v1_run", "", False, "#000000", [(274, 264), (274, 286)]),
            Edge("v1_run", "v1_ev", "", False, "#000000", [(274, 366), (274, 388)]),
            Edge("v2_in", "v2_run", "", False, "#000000", [(800, 264), (800, 286)]),
            Edge("v2_run", "v2_ev", "", False, "#000000", [(800, 366), (800, 388)]),
            Edge("v3_in", "v3_run", "", True, "#000000", [(1326, 264), (1326, 286)]),
            Edge("v3_run", "v3_ev", "", True, "#000000", [(1326, 366), (1326, 388)]),
            Edge("v1_ev", "pair", "Lulus", False, "#000000", [(274, 468), (274, 536)], (306, 510)),
            Edge("v2_ev", "pair", "Lulus", False, "#000000", [(800, 468), (800, 536)], (832, 510)),
            Edge("v3_ev", "pair", "Belum Diuji", True, "#000000", [(1326, 468), (1326, 536)], (1374, 510)),
        ],
    )
    diagrams.append(d8)

    return diagrams


def shape_inner_box(b: Box) -> Tuple[int, int, int, int]:
    """Return usable inner (pad_left, pad_right, pad_top, pad_bottom) so text never touches borders."""
    if b.shape == "io":
        return (30, 30, 8, 8)
    if b.shape == "prep":
        return (28, 28, 8, 8)
    if b.shape == "predef":
        return (24, 24, 8, 8)
    if b.shape == "disk":
        return (26, 28, 8, 8)
    if b.shape == "display":
        return (30, 26, 8, 8)
    if b.shape == "document":
        return (14, 14, 8, 16)
    if b.shape == "diamond":
        # Inscribed rectangle inside a rhombus for comfortable multi-line text
        px = max(46, int(b.w * 0.21))
        py = max(18, int(b.h * 0.22))
        return (px, px, py, py)
    if b.shape == "oval":
        return (22, 22, 8, 8)
    if b.shape == "group":
        return (14, 14, 8, 8)
    return (14, 14, 8, 8)


def fit_box_font_and_lines(b: Box, default_size: int = 13, min_size: int = 10) -> Tuple[int, List[str]]:
    """
    Deterministically choose a consistent font size (preferring default_size, shrinking
    smoothly by 0.5-1 px steps ONLY when needed) so wrapped text fits strictly inside
    the shape's inner bounding box with zero horizontal or vertical overflow.
    """
    pad_l, pad_r, pad_t, pad_b = shape_inner_box(b)
    avail_w = max(40, b.w - pad_l - pad_r)
    avail_h = max(18, b.h - pad_t - pad_b)

    if b.shape == "group":
        # Group header sits on 1 single crisp line near top-left
        for fs in (13, 12, 11, 10):
            if len(b.title) * (fs * 0.56) <= avail_w:
                return (fs, [b.title])
        return (10, [b.title])

    top_fs = b.font_size if b.font_size > 0 else default_size
    for fs in range(top_fs, min_size - 1, -1):
        char_w = fs * 0.56
        line_h = int(round(fs * 1.32))
        tlines = wrap_lines(b.title, avail_w, char_w)
        # Verify widest line AND total vertical height both fit strictly inside inner box
        max_line_px = max((len(ln) * char_w for ln in tlines), default=0.0)
        tot_h = len(tlines) * line_h
        if max_line_px <= avail_w and tot_h <= avail_h:
            return (fs, tlines)

    # Fallback at min_size
    char_w = min_size * 0.56
    return (min_size, wrap_lines(b.title, avail_w, char_w))


def audit_diagram_layout(diagrams: List[DiagramSpec]) -> List[str]:
    """Programmatically verify ZERO box-to-box overlap and ZERO text overflow across all diagrams."""
    issues: List[str] = []
    for spec in diagrams:
        # 1. Check sibling non-group box overlaps
        non_groups = [b for b in spec.boxes if b.shape != "group"]
        for i in range(len(non_groups)):
            a = non_groups[i]
            for j in range(i + 1, len(non_groups)):
                c = non_groups[j]
                if (a.x < c.x + c.w and a.x + a.w > c.x and
                        a.y < c.y + c.h and a.y + a.h > c.y):
                    issues.append(f"[{spec.slug}] BOX OVERLAP: {a.id} ({a.x},{a.y},{a.w}x{a.h}) vs {c.id} ({c.x},{c.y},{c.w}x{c.h})")

        # 2. Check every box stays inside canvas & fitted text stays inside inner box
        for b in spec.boxes:
            if b.x < 0 or b.y < 80 or b.x + b.w > spec.width or b.y + b.h > spec.height - 68:
                issues.append(f"[{spec.slug}] CANVAS BOUNDS: {b.id} exceeds drawable area")
            pad_l, pad_r, pad_t, pad_b = shape_inner_box(b)
            avail_w = max(40, b.w - pad_l - pad_r)
            avail_h = max(18, b.h - pad_t - pad_b)
            fs, tlines = fit_box_font_and_lines(b)
            line_h = int(round(fs * 1.32))
            if b.shape != "group":
                if len(tlines) * line_h > avail_h + 2:
                    issues.append(f"[{spec.slug}] TEXT VERTICAL OVERFLOW: {b.id} ({len(tlines)} lines @ {fs}px = {len(tlines)*line_h}px > {avail_h}px)")
            else:
                if len(b.title) * (fs * 0.56) > avail_w + 4:
                    issues.append(f"[{spec.slug}] GROUP TITLE OVERFLOW: {b.id} ('{b.title}' @ {fs}px > {avail_w}px)")

        # 3. For Block Diagrams (Levels 0..3): mathematically verify EVERY concrete subblock
        #    has >= 1 input, >= 1 output, AND a directed path reaching external system output!
        if spec.slug in ("01a_block_level0", "01b_block_level1", "01_block_esp32s3", "01d_block_level3_internal"):
            concrete_ids = {b.id for b in spec.boxes if b.shape != "group"}
            in_deg = {bid: 0 for bid in concrete_ids}
            out_deg = {bid: 0 for bid in concrete_ids}
            adj: Dict[str, List[str]] = {bid: [] for bid in concrete_ids}
            ext_out_srcs: List[str] = []
            for e in spec.edges:
                if e.dst in concrete_ids:
                    in_deg[e.dst] += 1
                if e.src in concrete_ids:
                    out_deg[e.src] += 1
                    if e.dst in concrete_ids:
                        adj[e.src].append(e.dst)
                    elif e.dst == "":
                        ext_out_srcs.append(e.src)
            # Reverse BFS from nodes that emit external outputs
            rev_adj: Dict[str, List[str]] = {bid: [] for bid in concrete_ids}
            for u, nbrs in adj.items():
                for v in nbrs:
                    rev_adj[v].append(u)
            can_reach_out = set(ext_out_srcs)
            queue = list(ext_out_srcs)
            while queue:
                cur = queue.pop(0)
                for prev in rev_adj[cur]:
                    if prev not in can_reach_out:
                        can_reach_out.add(prev)
                        queue.append(prev)
            for bid in sorted(concrete_ids):
                if in_deg[bid] == 0:
                    issues.append(f"[{spec.slug}] SUBBLOCK NO INPUT: {bid}")
                if out_deg[bid] == 0:
                    issues.append(f"[{spec.slug}] SUBBLOCK NO OUTPUT (DEAD-END): {bid}")
                if bid not in can_reach_out:
                    issues.append(f"[{spec.slug}] SUBBLOCK CANNOT REACH SYSTEM OUTPUT: {bid}")
    return issues


def wrap_lines(text: str, max_px: int, avg_char_px: float) -> List[str]:
    max_chars = max(12, int(max_px / avg_char_px))
    out: List[str] = []
    for raw_line in text.split("\n"):
        if not raw_line.strip():
            continue
        wrapped = textwrap.wrap(raw_line, width=max_chars, break_long_words=False, break_on_hyphens=False)
        out.extend(wrapped if wrapped else [raw_line])
    return out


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


def render_svg_shape(b: Box, fill: str, stroke: str, dash: str, sw: str) -> List[str]:
    x, y, w, h = b.x, b.y, b.w, b.h
    elems: List[str] = []
    if b.shape == "group":
        gfill = GROUP_BG_TINT.get(b.color, fill)
        elems.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="0" fill="{gfill}" stroke="#000000" stroke-width="2.0"{dash}/>')
    elif b.shape == "oval":
        rx = h // 2
        elems.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
    elif b.shape == "connector":
        cx, cy, r = x + w // 2, y + h // 2, min(w, h) // 2
        elems.append(f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="{fill}" stroke="{stroke}" stroke-width="2.2"{dash}/>')
    elif b.shape == "prep":
        cut = 20
        pts = f"{x+cut},{y} {x+w-cut},{y} {x+w},{y+h//2} {x+w-cut},{y+h} {x+cut},{y+h} {x},{y+h//2}"
        elems.append(f'<polygon points="{pts}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
    elif b.shape == "io":
        skew = 20
        pts = f"{x+skew},{y} {x+w},{y} {x+w-skew},{y+h} {x},{y+h}"
        elems.append(f'<polygon points="{pts}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
    elif b.shape == "predef":
        elems.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="0" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
        elems.append(f'<line x1="{x+14}" y1="{y}" x2="{x+14}" y2="{y+h}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
        elems.append(f'<line x1="{x+w-14}" y1="{y}" x2="{x+w-14}" y2="{y+h}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
    elif b.shape == "process":
        elems.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="0" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
    elif b.shape == "diamond":
        cx, cy = x + w // 2, y + h // 2
        pts = f"{cx},{y} {x+w},{cy} {cx},{y+h} {x},{cy}"
        elems.append(f'<polygon points="{pts}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
    elif b.shape == "display":
        tip = 24
        curve = 18
        d = (
            f"M {x+tip},{y} L {x+w-curve},{y} "
            f"Q {x+w},{y} {x+w},{y+h//2} "
            f"Q {x+w},{y+h} {x+w-curve},{y+h} "
            f"L {x+tip},{y+h} Q {x},{y+h//2} {x+tip},{y} Z"
        )
        elems.append(f'<path d="{d}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
    elif b.shape == "disk":
        # ISO Direct Data / Online Storage (left convex arc, right concave arc matching user's chart!)
        c = 16
        d = (
            f"M {x+c},{y} L {x+w},{y} "
            f"Q {x+w-c*1.4},{y+h//2} {x+w},{y+h} "
            f"L {x+c},{y+h} "
            f"Q {x-c*0.4},{y+h//2} {x+c},{y} Z"
        )
        elems.append(f'<path d="{d}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
    elif b.shape == "document":
        wave = 10
        d = (
            f"M {x},{y} L {x+w},{y} L {x+w},{y+h-wave} "
            f"Q {x+w*0.75:.1f},{y+h-wave*2.4:.1f} {x+w*0.5:.1f},{y+h-wave:.1f} "
            f"Q {x+w*0.25:.1f},{y+h+wave*0.6:.1f} {x},{y+h-wave:.1f} Z"
        )
        elems.append(f'<path d="{d}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{dash}/>')
    else:
        elems.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="0" fill="{fill}" stroke="#000000" stroke-width="{sw}"{dash}/>')
    return elems


def render_svg(spec: DiagramSpec) -> str:
    W, H = spec.width, spec.height
    bmap = {b.id: b for b in spec.boxes}
    lines: List[str] = [
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}">',
        '<defs>',
    ]
    for name, col in [("arr", "#000000")]:
        lines.append(f'  <marker id="{name}" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">')
        lines.append(f'    <path d="M 0 1 L 10 5 L 0 9 z" fill="{col}"/>')
        lines.append('  </marker>')
    lines.extend([
        '</defs>',
        '<style>',
        '  text { font-family: system-ui, -apple-system, "Segoe UI", Roboto, Arial, sans-serif; }',
        '  .title { font-size: 22px; font-weight: 700; fill: #0F172A; }',
        '  .takeaway { font-size: 13.5px; font-weight: 500; fill: #334155; }',
        '  .grp-title { font-size: 14px; font-weight: 700; letter-spacing: 0.01em; }',
        '  .box-title { font-size: 13px; font-weight: 700; }',
        '  .conn-title { font-size: 17px; font-weight: 800; }',
        '  .box-sub { font-size: 11.2px; font-weight: 400; fill: #1E293B; }',
        '  .badge-txt { font-size: 10px; font-weight: 700; fill: #FFFFFF; }',
        '  .edge-lbl { font-size: 11px; font-weight: 700; fill: #0F172A; }',
        '  .leg { font-size: 11.5px; fill: #334155; }',
        '</style>',
        f'<rect x="0" y="0" width="{W}" height="{H}" fill="#F8FAFC"/>',
        f'<rect x="0" y="0" width="{W}" height="80" fill="#FFFFFF"/>',
        f'<line x1="0" y1="80" x2="{W}" y2="80" stroke="#000000" stroke-width="1.5"/>',
        f'<text x="32" y="48" class="title">{html.escape(spec.title)}</text>',
    ])

    ordered_boxes = [b for b in spec.boxes if b.shape == "group"] + [b for b in spec.boxes if b.shape != "group"]
    for b in ordered_boxes:
        fill, stroke, tcol = PALETTE[b.color]
        dash = ""
        sw = "2.0"
        lines.extend(render_svg_shape(b, fill, stroke, dash, sw))

        pad_l, pad_r, pad_t, pad_b = shape_inner_box(b)
        fs, tlines = fit_box_font_and_lines(b)
        line_h = int(round(fs * 1.32))

        if b.shape == "group":
            lines.append(f'<text x="{b.x + pad_l}" y="{b.y + 23}" style="font-size:{fs}px;font-weight:700" fill="{tcol}">{html.escape(b.title)}</text>')
        elif b.shape == "connector":
            lines.append(f'<text x="{b.x + b.w // 2}" y="{b.y + b.h // 2 + 6}" text-anchor="middle" class="conn-title" fill="{tcol}">{html.escape(b.title)}</text>')
        elif b.shape == "oval":
            lines.append(f'<text x="{b.x + b.w // 2}" y="{b.y + b.h // 2 + int(fs*0.36)}" text-anchor="middle" style="font-size:{fs}px;font-weight:700" fill="{tcol}">{html.escape(b.title)}</text>')
        else:
            # Vertically & horizontally centered inside shape with fitted consistent font size!
            cx = b.x + b.w // 2
            tot_h = len(tlines) * line_h
            y_cur = b.y + (b.h - tot_h) // 2 + int(fs * 0.92)
            if b.shape == "document":
                y_cur -= 4
            for tl in tlines:
                lines.append(f'<text x="{cx}" y="{y_cur}" text-anchor="middle" style="font-size:{fs}px;font-weight:700" fill="{tcol}">{html.escape(tl)}</text>')
                y_cur += line_h

        if b.badge:
            bw = max(62, len(b.badge) * 7 + 14)
            bx = b.x + b.w - bw - (16 if b.shape in ("disk", "display", "io") else 8)
            by = (b.y + 6) if b.shape == "group" else (b.y + b.h - 24)
            lines.append(f'<rect x="{bx}" y="{by}" width="{bw}" height="18" rx="4" fill="{stroke}"/>')
            lines.append(f'<text x="{bx + bw // 2}" y="{by + 12.5}" text-anchor="middle" class="badge-txt">{html.escape(b.badge)}</text>')

    for e in spec.edges:
        if e.pts:
            pts = e.pts
        else:
            sb, db = bmap[e.src], bmap[e.dst]
            pts = orthogonal_points(box_anchor(sb, db), box_anchor(db, sb))
        pstr = " ".join(f"{x},{y}" for x, y in pts)
        mk_attr = ' marker-end="url(#arr)"' if e.arrow else ""
        lines.append(f'<polyline points="{pstr}" fill="none" stroke="#000000" stroke-width="2.0"{mk_attr}/>')
        if e.label:
            if e.label_pos:
                lx, ly = e.label_pos
            else:
                mid = pts[len(pts) // 2]
                prev = pts[max(0, len(pts) // 2 - 1)]
                lx, ly = (mid[0] + prev[0]) // 2, (mid[1] + prev[1]) // 2
            if e.label_boxed:
                lw = len(e.label) * 7.0 + 12
                lines.append(f'<rect x="{lx - lw/2:.1f}" y="{ly - 11}" width="{lw:.1f}" height="18" rx="2" fill="#FFFFFF" fill-opacity="0.98" stroke="#000000" stroke-width="0.8"/>')
                lines.append(f'<text x="{lx}" y="{ly + 2}" text-anchor="middle" class="edge-lbl">{html.escape(e.label)}</text>')
            else:
                io_fs = 15 if spec.slug == "01a_block_level0" else 13
                lines.append(f'<text x="{lx}" y="{ly + 2}" text-anchor="{e.label_align}" class="edge-lbl" style="font-size:{io_fs}px">{html.escape(e.label)}</text>')

    # TA Legend Footer Bar
    fy = H - 68
    lines.append(f'<rect x="0" y="{fy}" width="{W}" height="68" fill="#FFFFFF"/>')
    lines.append(f'<line x1="0" y1="{fy}" x2="{W}" y2="{fy}" stroke="#CBD5E1" stroke-width="1.2"/>')
    legend_items = [
        ("pink", "Casing/Node"), ("orange", "Akuisisi"), ("yellow", "DSP & Storage"),
        ("green", "Komunikasi/UI"), ("purple", "Daya/Boot"), ("blue", "Sistem Pusat"),
        ("red", "Error/Recovery"), ("gray", "Terminator/User"),
    ]
    lx = 32
    for col, lbl in legend_items:
        f, s, _ = PALETTE[col]
        lines.append(f'<rect x="{lx}" y="{fy + 14}" width="16" height="14" rx="3" fill="{f}" stroke="{s}" stroke-width="1.6"/>')
        lines.append(f'<text x="{lx + 22}" y="{fy + 25}" class="leg">{lbl}</text>')
        lx += 146
    lines.append(f'<text x="32" y="{fy + 51}" class="leg">{html.escape(spec.legend_note)}</text>')
    lines.append(f'<text x="{W - 32}" y="{fy + 51}" text-anchor="end" class="leg">SONOMETRI V1 — ISO Flowchart &amp; Editorial Offline SVG</text>')
    lines.append('</svg>')
    return "\n".join(lines)


def drawio_shape_style(b: Box) -> str:
    """Return authentic draw.io native ISO flowchart shape style string with fitted consistent fontSize."""
    fs, _ = fit_box_font_and_lines(b)
    if b.shape == "oval":
        return f"rounded=1;arcSize=50;whiteSpace=wrap;html=1;fontStyle=1;fontSize={fs};"
    if b.shape == "connector":
        return "ellipse;aspect=fixed;whiteSpace=wrap;html=1;fontStyle=1;fontSize=15;"
    if b.shape == "prep":
        return f"shape=hexagon;perimeter=hexagonPerimeter2;whiteSpace=wrap;html=1;fixedSize=1;size=20;spacingLeft=18;spacingRight=18;fontStyle=1;fontSize={fs};"
    if b.shape == "io":
        return f"shape=parallelogram;perimeter=parallelogramPerimeter;whiteSpace=wrap;html=1;fixedSize=1;size=20;spacingLeft=18;spacingRight=18;fontStyle=1;fontSize={fs};"
    if b.shape == "process":
        return f"rounded=0;whiteSpace=wrap;html=1;spacingLeft=10;spacingRight=10;fontStyle=1;fontSize={fs};"
    if b.shape == "predef":
        return f"shape=process;whiteSpace=wrap;html=1;backgroundOutline=1;size=0.04;spacingLeft=16;spacingRight=16;fontStyle=1;fontSize={fs};"
    if b.shape == "diamond":
        return f"rhombus;whiteSpace=wrap;html=1;spacingLeft=16;spacingRight=16;fontStyle=1;fontSize={fs};"
    if b.shape == "display":
        return f"shape=display;whiteSpace=wrap;html=1;spacingLeft=22;spacingRight=18;fontStyle=1;fontSize={fs};"
    if b.shape == "disk":
        return f"shape=mxgraph.flowchart.direct_data;whiteSpace=wrap;html=1;spacingLeft=18;spacingRight=20;fontStyle=1;fontSize={fs};"
    if b.shape == "document":
        return f"shape=document;whiteSpace=wrap;html=1;boundedLbl=1;backgroundOutline=1;size=0.18;spacingLeft=12;spacingRight=12;fontStyle=1;fontSize={fs};"
    if b.shape == "group":
        return f"rounded=0;whiteSpace=wrap;html=1;verticalAlign=top;align=left;spacingLeft=12;spacingTop=8;fontStyle=1;fontSize={fs};"
    return f"rounded=0;whiteSpace=wrap;html=1;align=center;verticalAlign=middle;spacingLeft=10;spacingRight=10;fontStyle=1;fontSize={fs};"


def build_drawio_xml(diagrams: List[DiagramSpec]) -> str:
    root = ET.Element("mxfile", host="SONOMETRI-Generator", modified="2026-12-10T14:15:00Z", version="24.7.0", type="device")
    for idx, spec in enumerate(diagrams, start=1):
        diag = ET.SubElement(root, "diagram", id=f"page_{idx}_{spec.slug}", name=spec.page_name)
        model = ET.SubElement(
            diag, "mxGraphModel", dx=str(spec.width), dy=str(spec.height),
            grid="1", gridSize="10", guides="1", tooltips="1", connect="1", arrows="1", fold="1",
            page="1", pageScale="1", pageWidth=str(spec.width), pageHeight=str(spec.height),
        )
        mroot = ET.SubElement(model, "root")
        ET.SubElement(mroot, "mxCell", id="0")
        ET.SubElement(mroot, "mxCell", id="1", parent="0")

        c_title = ET.SubElement(
            mroot, "mxCell", id=f"title_{idx}",
            value=spec.title,
            style="rounded=0;whiteSpace=wrap;html=1;align=left;verticalAlign=middle;spacingLeft=16;fillColor=#FFFFFF;strokeColor=#000000;fontColor=#000000;fontStyle=1;fontSize=15;",
            vertex="1", parent="1",
        )
        ET.SubElement(c_title, "mxGeometry", x="20", y="14", width=str(spec.width - 40), height="56", **{"as": "geometry"})

        ordered_boxes = [b for b in spec.boxes if b.shape == "group"] + [b for b in spec.boxes if b.shape != "group"]
        for b in ordered_boxes:
            fill, stroke, tcol = PALETTE[b.color]
            if b.shape == "group":
                fill = GROUP_BG_TINT.get(b.color, fill)
            dash_style = "dashed=0;"
            badge_str = f" [{b.badge}]" if b.badge else ""
            # Keep title verbatim on line 1 so check_flow_trace.py matches 100%!
            val = f"{b.title}{badge_str}" + (f"\n{b.subtitle}" if b.subtitle else "")
            style = (
                f"{drawio_shape_style(b)}fillColor={fill};strokeColor={stroke};"
                f"fontColor={tcol};strokeWidth=2;{dash_style}shadow=0;"
            )
            cell = ET.SubElement(mroot, "mxCell", id=f"n_{idx}_{b.id}", value=val, style=style, vertex="1", parent="1")
            ET.SubElement(cell, "mxGeometry", x=str(b.x), y=str(b.y), width=str(b.w), height=str(b.h), **{"as": "geometry"})

        for e_i, e in enumerate(spec.edges):
            dash_s = "dashed=0;"
            arr_s = "" if e.arrow else "endArrow=none;"
            estyle = (
                f"edgeStyle=orthogonalEdgeStyle;rounded=0;orthogonalLoop=1;jettySize=auto;html=1;"
                f"strokeColor=#000000;strokeWidth=2;{dash_s}{arr_s}fontSize=12;fontStyle=1;"
                f"labelBackgroundColor=#FFFFFF;fontColor=#000000;"
            )
            ecell_attrs = {
                "id": f"e_{idx}_{e_i}",
                "value": e.label,
                "style": estyle,
                "edge": "1",
                "parent": "1",
            }
            if e.src:
                ecell_attrs["source"] = f"n_{idx}_{e.src}"
            if e.dst and not e.target_is_point:
                ecell_attrs["target"] = f"n_{idx}_{e.dst}"
            ecell = ET.SubElement(mroot, "mxCell", **ecell_attrs)
            egeom = ET.SubElement(ecell, "mxGeometry", relative="1", **{"as": "geometry"})
            if not e.src and e.pts:
                sx, sy = e.pts[0]
                ET.SubElement(egeom, "mxPoint", x=str(sx), y=str(sy), **{"as": "sourcePoint"})
            if (not e.dst or e.target_is_point) and e.pts:
                tx, ty = e.pts[-1]
                ET.SubElement(egeom, "mxPoint", x=str(tx), y=str(ty), **{"as": "targetPoint"})
            if len(e.pts) > 2:
                arr = ET.SubElement(egeom, "Array", **{"as": "points"})
                for px, py in e.pts[1:-1]:
                    ET.SubElement(arr, "mxPoint", x=str(px), y=str(py))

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
  .frame{{background:#FFFFFF;border-radius:12px;padding:8px;max-width:2460px;margin:0 auto;border:1px solid #334155}}
  svg{{width:100%;height:auto;display:block}}
  .meta{{max-width:2460px;margin:10px auto 0;color:#94A3B8;font-size:13px}}
</style>
</head>
<body>
<div class="bar">
  <div><strong>{html.escape(spec.title)}</strong></div>
  <div><a href="index.html">&larr; Indeks Semua Diagram (Offline)</a> | <a href="{spec.slug}.svg" download>Unduh SVG</a> | <a href="{spec.slug}.png" download>Unduh PNG</a></div>
</div>
<div class="frame">{svg_text}</div>
<div class="meta">Takeaway: {html.escape(spec.takeaway)} | Sumber editable: <code>SONOMETRI.drawio</code> (halaman <code>{spec.page_name}</code>). Zero CDN / 100% offline.</div>
</body>
</html>
"""


def render_index_html(diagrams: List[DiagramSpec]) -> str:
    def make_card(spec: DiagramSpec, kind: str) -> str:
        badge_col = "#0284C7" if kind == "BLOCK DIAGRAM" else "#7C3AED"
        return f"""
  <article class="card">
    <span class="pill" style="background:{badge_col}">{kind}</span>
    <h2>{html.escape(spec.title)}</h2>
    <p>{html.escape(spec.takeaway)}</p>
    <a href="{spec.slug}.html"><img src="{spec.slug}.svg" alt="{html.escape(spec.title)}"></a>
    <div class="links">
      <a class="btn" href="{spec.slug}.html">Buka Halaman Mandiri</a>
      <a class="btn sec" href="{spec.slug}.svg">SVG</a>
      <a class="btn sec" href="{spec.slug}.png">PNG</a>
    </div>
  </article>"""

    block_cards = [make_card(s, "BLOCK DIAGRAM") for s in diagrams if "Block Diagram" in s.title]
    flow_cards  = [make_card(s, "FLOWCHART ISO 5807") for s in diagrams if "Flowchart" in s.title]
    return f"""<!doctype html>
<html lang="id">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SONOMETRI — Indeks Block Diagram (Datapath) &amp; Flowchart ISO 5807 (Offline)</title>
<style>
  *{{box-sizing:border-box;font-family:system-ui,-apple-system,"Segoe UI",Roboto,Arial,sans-serif}}
  body{{margin:0;padding:24px;background:#0F172A;color:#F8FAFC}}
  header,section{{max-width:1440px;margin:0 auto 28px}}
  header{{border-bottom:1px solid #334155;padding-bottom:16px}}
  h1{{margin:0 0 8px;font-size:26px}} .sub{{color:#94A3B8;font-size:14px;margin:0}}
  h3.sec-title{{margin:0 0 14px;font-size:19px;color:#E2E8F0;border-left:4px solid #38BDF8;padding-left:10px}}
  .grid{{display:grid;grid-template-columns:repeat(auto-fit,minmax(560px,1fr));gap:20px}}
  .card{{background:#1E293B;border:1px solid #334155;border-radius:12px;padding:16px}}
  .pill{{display:inline-block;padding:2px 8px;border-radius:4px;font-size:11px;font-weight:700;color:#FFFFFF;margin-bottom:8px;letter-spacing:0.04em}}
  .card h2{{margin:0 0 6px;font-size:16.5px;color:#F8FAFC}}
  .card p{{margin:0 0 12px;font-size:13px;color:#CBD5E1;line-height:1.45}}
  .card img{{width:100%;height:auto;border-radius:8px;background:#FFFFFF;border:1px solid #475569;display:block}}
  .links{{display:flex;gap:8px;margin-top:12px;flex-wrap:wrap}}
  .btn{{background:#0284C7;color:#FFFFFF;padding:6px 12px;border-radius:6px;font-size:12.5px;font-weight:600;text-decoration:none}}
  .btn.sec{{background:#334155;color:#E2E8F0}}
</style>
</head>
<body>
<header>
  <h1>SONOMETRI V1 — Paket 14 Diagram: Block Diagram (Datapath) &amp; Flowchart ISO 5807 (Offline)</h1>
  <p class="sub">Sumber editable multi-halaman: <code>SONOMETRI.drawio</code> | Pemisahan tegas antara <strong>Block Diagram (Arsitektur/Datapath)</strong> dan <strong>Flowchart (Alur Proses Mulai–Selesai ISO 5807)</strong> | 25/25 ID cocok verbatim dengan kode C++ via <code>FLOW_TRACE.csv</code>.</p>
</header>
<section>
  <h3 class="sec-title">A. Block Diagram / Arsitektur Datapath ({len(block_cards)} Halaman — Kotak Modul &amp; Aliran Data/Daya)</h3>
  <div class="grid">{''.join(block_cards)}</div>
</section>
<section>
  <h3 class="sec-title">B. Flowchart / Alur Proses ISO 5807 ({len(flow_cards)} Halaman — Mulai, Keputusan, Input/Output, Selesai)</h3>
  <div class="grid">{''.join(flow_cards)}</div>
</section>
</body>
</html>
"""


def render_png_via_pillow(spec: DiagramSpec, out_png: Path) -> None:
    """Crisp Pillow PNG renderer matching every ISO shape & word-wrapped text 1:1."""
    from PIL import Image, ImageDraw, ImageFont

    W, H = spec.width, spec.height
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
    f_grp   = load_font(14, True)
    f_bttl  = load_font(13, True)
    f_conn  = load_font(17, True)
    f_bsub  = load_font(11, False)
    f_badge = load_font(10, True)
    f_edge  = load_font(11, True)
    f_leg   = load_font(11, False)

    def text_w(txt: str, fnt) -> float:
        bb = dr.textbbox((0, 0), txt, font=fnt)
        return float(bb[2] - bb[0])

    def wrap_px(txt: str, max_px: int, fnt) -> List[str]:
        out: List[str] = []
        for raw in txt.split("\n"):
            if not raw.strip():
                continue
            words = raw.split(" ")
            cur = ""
            for wd in words:
                cand = (cur + " " + wd).strip()
                if text_w(cand, fnt) <= max_px or not cur:
                    cur = cand
                else:
                    out.append(cur)
                    cur = wd
            if cur:
                out.append(cur)
        return out

    def draw_dashed_poly(pts: List[Tuple[float, float]], color: str, width: int = 2, dash: int = 8) -> None:
        for i in range(len(pts)):
            ax, ay = pts[i]
            bx, by = pts[(i + 1) % len(pts)]
            dist = math.hypot(bx - ax, by - ay)
            if dist <= 0:
                continue
            steps = int(dist // (dash * 2)) + 1
            for s in range(steps):
                t0 = min(1.0, (s * 2 * dash) / dist)
                t1 = min(1.0, ((s * 2 + 1) * dash) / dist)
                dr.line([ax + (bx - ax) * t0, ay + (by - ay) * t0,
                         ax + (bx - ax) * t1, ay + (by - ay) * t1], fill=color, width=width)

    def draw_poly_shape(pts: List[Tuple[float, float]], fill: str, stroke: str, dashed: bool) -> None:
        (void_d := dashed)
        dr.polygon(pts, fill=fill, outline="#000000")
        dr.line(pts + [pts[0]], fill="#000000", width=2)

    # Header (1 clear title only, ZERO subtitle!)
    dr.rectangle([0, 0, W, 80], fill="#FFFFFF")
    dr.line([0, 80, W, 80], fill="#000000", width=2)
    dr.text((32, 26), spec.title, fill="#000000", font=f_title)

    ordered_boxes = [b for b in spec.boxes if b.shape == "group"] + [b for b in spec.boxes if b.shape != "group"]
    bmap = {b.id: b for b in spec.boxes}

    for b in ordered_boxes:
        fill, stroke, tcol = PALETTE[b.color]
        x0, y0, x1, y1 = b.x, b.y, b.x + b.w, b.y + b.h
        cx, cy = b.x + b.w / 2.0, b.y + b.h / 2.0

        if b.shape == "group":
            gfill = GROUP_BG_TINT.get(b.color, fill)
            dr.rectangle([x0, y0, x1, y1], fill=gfill, outline="#000000", width=2)
        elif b.shape == "oval":
            dr.rounded_rectangle([x0, y0, x1, y1], radius=b.h // 2, fill=fill, outline=stroke, width=2)
        elif b.shape == "connector":
            dr.ellipse([x0, y0, x1, y1], fill=fill, outline=stroke, width=2)
        elif b.shape == "prep":
            c = 20
            pts = [(x0 + c, y0), (x1 - c, y0), (x1, cy), (x1 - c, y1), (x0 + c, y1), (x0, cy)]
            draw_poly_shape(pts, fill, stroke, b.dashed)
        elif b.shape == "io":
            sk = 20
            pts = [(x0 + sk, y0), (x1, y0), (x1 - sk, y1), (x0, y1)]
            draw_poly_shape(pts, fill, stroke, b.dashed)
        elif b.shape == "process":
            draw_poly_shape([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], fill, stroke, b.dashed)
        elif b.shape == "predef":
            draw_poly_shape([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], fill, stroke, b.dashed)
            dr.line([(x0 + 14, y0), (x0 + 14, y1)], fill=stroke, width=2)
            dr.line([(x1 - 14, y0), (x1 - 14, y1)], fill=stroke, width=2)
        elif b.shape == "diamond":
            pts = [(cx, y0), (x1, cy), (cx, y1), (x0, cy)]
            draw_poly_shape(pts, fill, stroke, b.dashed)
        elif b.shape == "display":
            # Left pointed curve, right rounded arc
            pts = [(x0 + 24, y0), (x1 - 16, y0)]
            for deg in range(-90, 91, 15):
                ang = math.radians(deg)
                pts.append((x1 - 16 + 16 * math.cos(ang), cy + (b.h / 2.0) * math.sin(ang)))
            pts.extend([(x0 + 24, y1), (x0, cy)])
            draw_poly_shape(pts, fill, stroke, b.dashed)
        elif b.shape == "disk":
            # Left convex arc + right concave arc (ISO Direct Data / Online Storage)
            c = 16
            pts = []
            # Top edge
            pts.append((x0 + c, y0))
            pts.append((x1, y0))
            # Right concave curve
            for i in range(1, 12):
                t = i / 12.0
                ang = math.pi * t
                pts.append((x1 - c * 0.9 * math.sin(ang), y0 + b.h * t))
            pts.append((x1, y1))
            pts.append((x0 + c, y1))
            # Left convex curve
            for i in range(1, 12):
                t = 1.0 - i / 12.0
                ang = math.pi * t
                pts.append((x0 + c - c * 0.9 * math.sin(ang), y0 + b.h * t))
            draw_poly_shape(pts, fill, stroke, b.dashed)
        elif b.shape == "document":
            wave = 9
            pts = [(x0, y0), (x1, y0), (x1, y1 - wave)]
            for i in range(1, 16):
                t = 1.0 - i / 16.0
                wx = x0 + b.w * t
                wy = (y1 - wave) - wave * 0.9 * math.sin(2.0 * math.pi * t)
                pts.append((wx, wy))
            pts.append((x0, y1 - wave))
            draw_poly_shape(pts, fill, stroke, b.dashed)
        else:
            dr.rectangle([x0, y0, x1, y1], fill=fill, outline="#000000", width=2)

        # Auto-fitted consistent crisp font size matching exact Pillow glyph metrics!
        pad_l, pad_r, pad_t, pad_b = shape_inner_box(b)
        avail_w = max(40, b.w - pad_l - pad_r)
        avail_h = max(18, b.h - pad_t - pad_b)

        if b.shape == "group":
            chosen_f = f_grp
            for fsz in (13, 12, 11, 10):
                cand_f = load_font(fsz, True)
                if text_w(b.title, cand_f) <= avail_w:
                    chosen_f = cand_f
                    break
            dr.text((x0 + pad_l, y0 + 8), b.title, fill=tcol, font=chosen_f)
        elif b.shape == "connector":
            tw = text_w(b.title, f_conn)
            dr.text((cx - tw / 2.0, cy - 10), b.title, fill=tcol, font=f_conn)
        elif b.shape == "oval":
            chosen_f = f_bttl
            for fsz in (13, 12, 11, 10):
                cand_f = load_font(fsz, True)
                if text_w(b.title, cand_f) <= avail_w:
                    chosen_f = cand_f
                    break
            tw = text_w(b.title, chosen_f)
            dr.text((cx - tw / 2.0, cy - 8), b.title, fill=tcol, font=chosen_f)
        else:
            top_fs = b.font_size if b.font_size > 0 else 13
            chosen_f = load_font(10, True)
            chosen_lines = wrap_px(b.title, avail_w, chosen_f)
            chosen_lh = 14
            for fsz in range(top_fs, 9, -1):
                cand_f = load_font(fsz, True)
                cand_lh = int(round(fsz * 1.32))
                cand_lines = wrap_px(b.title, avail_w, cand_f)
                max_lw = max((text_w(ln, cand_f) for ln in cand_lines), default=0.0)
                if max_lw <= avail_w and len(cand_lines) * cand_lh <= avail_h:
                    chosen_f = cand_f
                    chosen_lines = cand_lines
                    chosen_lh = cand_lh
                    break
            tot_h = len(chosen_lines) * chosen_lh
            y_cur = cy - tot_h / 2.0 - (4 if b.shape == "document" else 0)
            for tl in chosen_lines:
                dr.text((cx - text_w(tl, chosen_f) / 2.0, y_cur), tl, fill=tcol, font=chosen_f)
                y_cur += chosen_lh

        if b.badge:
            bw = max(62, int(text_w(b.badge, f_badge)) + 14)
            bx = x1 - bw - (16 if b.shape in ("disk", "display", "io") else 8)
            by = (y0 + 6) if b.shape == "group" else (y1 - 24)
            dr.rounded_rectangle([bx, by, bx + bw, by + 18], radius=4, fill=stroke)
            dr.text((bx + 7, by + 3), b.badge, fill="#FFFFFF", font=f_badge)

    # Edges & Arrowheads (100% SOLID BLACK #000000, ZERO DOTTED LINES!)
    for e in spec.edges:
        if e.pts:
            pts = e.pts
        else:
            sb, db = bmap[e.src], bmap[e.dst]
            pts = orthogonal_points(box_anchor(sb, db), box_anchor(db, sb))
        for p_a, p_b in zip(pts[:-1], pts[1:]):
            dr.line([p_a, p_b], fill="#000000", width=2)
        if e.arrow:
            px, py = pts[-2]
            ex, ey = pts[-1]
            dx, dy = ex - px, ey - py
            mag = max(1.0, math.hypot(dx, dy))
            ux, uy = dx / mag, dy / mag
            dr.polygon([(ex, ey), (ex - ux * 10 - uy * 5, ey - uy * 10 + ux * 5),
                        (ex - ux * 10 + uy * 5, ey - uy * 10 - ux * 5)], fill="#000000")
        if e.label:
            if e.label_pos:
                lx, ly = e.label_pos
            else:
                mid = pts[len(pts) // 2]
                prev = pts[max(0, len(pts) // 2 - 1)]
                lx, ly = (mid[0] + prev[0]) // 2, (mid[1] + prev[1]) // 2
            if e.label_boxed:
                lw = int(text_w(e.label, f_edge)) + 12
                dr.rectangle([lx - lw // 2, ly - 10, lx + lw // 2, ly + 8], fill="#FFFFFF", outline="#000000")
                dr.text((lx - lw // 2 + 6, ly - 8), e.label, fill="#000000", font=f_edge)
            else:
                io_fnt = load_font(15 if spec.slug == "01a_block_level0" else 13, True)
                tw = text_w(e.label, io_fnt)
                tx = lx if e.label_align == "start" else (lx - tw if e.label_align == "end" else lx - tw / 2.0)
                dr.text((tx, ly - (13 if spec.slug == "01a_block_level0" else 11)), e.label, fill="#000000", font=io_fnt)

    # Legend footer
    fy = H - 68
    dr.rectangle([0, fy, W, H], fill="#FFFFFF")
    dr.line([0, fy, W, fy], fill="#CBD5E1", width=1)
    legend_items = [
        ("pink", "Casing/Node"), ("orange", "Akuisisi"), ("yellow", "DSP & Storage"),
        ("green", "Komunikasi/UI"), ("purple", "Daya/Boot"), ("blue", "Sistem Pusat"),
        ("red", "Error/Recovery"), ("gray", "Terminator/User"),
    ]
    lx = 32
    for col, lbl in legend_items:
        f, s, _ = PALETTE[col]
        dr.rectangle([lx, fy + 14, lx + 16, fy + 28], fill=f, outline=s, width=2)
        dr.text((lx + 22, fy + 13), lbl, fill="#334155", font=f_leg)
        lx += 146
    dr.text((32, fy + 40), spec.legend_note, fill="#334155", font=f_leg)
    img.save(out_png, format="PNG")


def main() -> None:
    out_dir = Path(__file__).resolve().parents[1] / "docs" / "diagrams"
    out_dir.mkdir(parents=True, exist_ok=True)
    diagrams = make_diagrams()

    # Automated layout & text-fit audit across all 14 pages!
    issues = audit_diagram_layout(diagrams)
    print(f"=== Automated Layout & Text-Fit Audit across {len(diagrams)} pages: {len(issues)} issues ===")
    for iss in issues:
        print("  WARN:", iss)

    drawio_xml = build_drawio_xml(diagrams)
    drawio_path = out_dir / "SONOMETRI.drawio"
    drawio_path.write_text(drawio_xml, encoding="utf-8")
    print(f"Wrote {drawio_path.name} ({len(drawio_xml):,} chars, {len(diagrams)} pages)")

    for spec in diagrams:
        svg_text = render_svg(spec)
        (out_dir / f"{spec.slug}.svg").write_text(svg_text, encoding="utf-8")
        (out_dir / f"{spec.slug}.html").write_text(render_standalone_html(spec, svg_text), encoding="utf-8")
        render_png_via_pillow(spec, out_dir / f"{spec.slug}.png")
        print(f"Generated {spec.slug}.svg / .html / .png ({spec.width}x{spec.height})")

    (out_dir / "index.html").write_text(render_index_html(diagrams), encoding="utf-8")
    print("Generated docs/diagrams/index.html (100% offline)")


if __name__ == "__main__":
    main()
