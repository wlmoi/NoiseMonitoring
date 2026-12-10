#!/usr/bin/env python3
"""
SONOMETRI V1: Pure IEEE 1-Column Conference Academic PDF Generator
- 100% Unified Times New Roman (TrueType Unicode) + STIX Math Typography
- Zero raw underscores (_) in visible text, headings, tables, and plots
- Zero em-dashes
- Single cohesive IEEE Navy/Monochrome academic palette
- True IEEE booktabs simple academic tables (no heavy fills, no vertical gridlines)
- Explicit end-to-end state-to-state mathematical derivations

Author Credit:
  William Anthony
  School of Electrical Engineering and Informatics
  Institut Teknologi Bandung
  willomooi@gmail.com
"""

from __future__ import annotations

import io
import json
import zipfile
from pathlib import Path
from typing import List, Tuple

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from PIL import Image as PILImage

import numpy as np
from scipy import signal

from reportlab.lib import colors
from reportlab.lib.enums import TA_CENTER, TA_JUSTIFY, TA_LEFT, TA_RIGHT
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import ParagraphStyle, getSampleStyleSheet
from reportlab.lib.units import mm
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.pdfmetrics import registerFontFamily
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (
    HRFlowable,
    Image,
    KeepTogether,
    Paragraph,
    SimpleDocTemplate,
    Spacer,
    Table,
    TableStyle,
)

ROOT = Path(__file__).resolve().parents[1]
OUT_PDF = ROOT / "docs" / "SONOMETRI_Penurunan_Matematis_DSP_EndToEnd.pdf"
EQ_CACHE_DIR = ROOT / "build" / "pdf_eq_cache_v3"
EQ_CACHE_DIR.mkdir(parents=True, exist_ok=True)

# Register unified TrueType Times New Roman across the entire PDF (full Unicode Greek & Math support)
WIN_FONTS = Path(r"C:\Windows\Fonts")
pdfmetrics.registerFont(TTFont("TNR", str(WIN_FONTS / "times.ttf")))
pdfmetrics.registerFont(TTFont("TNR-Bold", str(WIN_FONTS / "timesbd.ttf")))
pdfmetrics.registerFont(TTFont("TNR-Italic", str(WIN_FONTS / "timesi.ttf")))
pdfmetrics.registerFont(TTFont("TNR-BoldItalic", str(WIN_FONTS / "timesbi.ttf")))
registerFontFamily("TNR", normal="TNR", bold="TNR-Bold", italic="TNR-Italic", boldItalic="TNR-BoldItalic")

# Match matplotlib math and plot typography to Times / STIX
plt.rcParams["mathtext.fontset"] = "stix"
plt.rcParams["font.family"] = "serif"
plt.rcParams["font.serif"] = ["Times New Roman", "STIXGeneral", "DejaVu Serif"]

# Single cohesive IEEE Academic Palette (zero rainbow colors)
INK = colors.HexColor("#111827")
SUB_INK = colors.HexColor("#374151")
MUTED = colors.HexColor("#6B7280")
NAVY = colors.HexColor("#1E3A5F")
RULE = colors.HexColor("#CBD5E1")
TINT = colors.HexColor("#F8FAFC")


def render_equation_lines_png(lines: List[str], eq_key: str, font_size: float = 14.8) -> Tuple[Path, float, float]:
    """Render one or more stacked LaTeX equations at crisp 300-DPI STIX scale on #F8FAFC background."""
    safe_name = f"eq_{eq_key.replace('.', '_')}.png"
    out_path = EQ_CACHE_DIR / safe_name

    n_lines = len(lines)
    fig_h = max(0.72, 0.56 * n_lines + 0.14)
    fig = plt.figure(figsize=(8.2, fig_h), dpi=300, facecolor="#F8FAFC")
    ax = fig.add_axes([0, 0, 1, 1], facecolor="#F8FAFC")
    ax.axis("off")

    for idx, expr in enumerate(lines):
        y_pos = 1.0 - (idx + 0.5) / n_lines
        ax.text(0.5, y_pos, f"${expr}$", fontsize=font_size, ha="center", va="center", color="#111827")

    buf = io.BytesIO()
    fig.savefig(buf, format="png", dpi=300, bbox_inches="tight", pad_inches=0.07, transparent=False, facecolor="#F8FAFC")
    plt.close(fig)
    buf.seek(0)
    pil_img = PILImage.open(buf).convert("RGB")
    pil_img.save(out_path, format="PNG")
    w_px, h_px = pil_img.size
    return out_path, (w_px / 300.0) * 72.0, (h_px / 300.0) * 72.0


def make_eq(
    latex_or_lines: str | List[str],
    eq_num: str,
    styles,
    max_width_pt: float = 424.0,
    font_size: float = 14.6,
):
    lines = [latex_or_lines] if isinstance(latex_or_lines, str) else latex_or_lines
    path, w_pt, h_pt = render_equation_lines_png(lines, eq_num, font_size=font_size)
    scale = min(1.0, max_width_pt / max(1.0, w_pt))
    img = Image(str(path), width=w_pt * scale, height=h_pt * scale)
    num_p = Paragraph(f"({eq_num})", styles["EqNum"])
    tbl = Table([[img, num_p]], colWidths=[max_width_pt + 12, 40])
    tbl.setStyle(
        TableStyle(
            [
                ("BACKGROUND", (0, 0), (-1, -1), TINT),
                ("LINEABOVE", (0, 0), (-1, 0), 0.5, RULE),
                ("LINEBELOW", (0, -1), (-1, -1), 0.5, RULE),
                ("LINEBEFORE", (0, 0), (0, -1), 2.2, NAVY),
                ("ALIGN", (0, 0), (0, 0), "CENTER"),
                ("ALIGN", (1, 0), (1, 0), "RIGHT"),
                ("VALIGN", (0, 0), (-1, -1), "MIDDLE"),
                ("TOPPADDING", (0, 0), (-1, -1), 6.5),
                ("BOTTOMPADDING", (0, 0), (-1, -1), 6.5),
                ("LEFTPADDING", (0, 0), (0, 0), 6),
                ("RIGHTPADDING", (1, 0), (1, 0), 6),
            ]
        )
    )
    return KeepTogether([Spacer(1, 3.0), tbl, Spacer(1, 5.0)])


def make_why(question: str, answer: str, styles):
    """Unified, calm IEEE academic intuition note (single cohesive Navy/Slate palette)."""
    p = Paragraph(f"<b><i>Intuisi Rekayasa: {question}</i></b><br/>{answer}", styles["WhyBox"])
    tbl = Table([[p]], colWidths=[476])
    tbl.setStyle(
        TableStyle(
            [
                ("BACKGROUND", (0, 0), (-1, -1), TINT),
                ("LINEABOVE", (0, 0), (-1, 0), 0.5, RULE),
                ("LINEBELOW", (0, -1), (-1, -1), 0.5, RULE),
                ("LINEBEFORE", (0, 0), (0, -1), 2.4, NAVY),
                ("TOPPADDING", (0, 0), (-1, -1), 6.0),
                ("BOTTOMPADDING", (0, 0), (-1, -1), 6.0),
                ("LEFTPADDING", (0, 0), (-1, -1), 10),
                ("RIGHTPADDING", (0, 0), (-1, -1), 10),
            ]
        )
    )
    return KeepTogether([Spacer(1, 3.0), tbl, Spacer(1, 5.0)])


def make_booktabs_table(
    caption: str,
    headers: List[str],
    rows: List[List[str]],
    col_widths: List[float],
    styles,
    right_cols: List[int] | None = None,
    center_cols: List[int] | None = None,
):
    """True IEEE LaTeX booktabs academic table: white background, top/mid/bottom rules, zero vertical lines."""
    right_cols = right_cols or []
    center_cols = center_cols or []

    def hdr_style(col_idx: int):
        if col_idx in right_cols:
            return styles["TblHdrR"]
        if col_idx in center_cols:
            return styles["TblHdrC"]
        return styles["TblHdrL"]

    def cell_style(col_idx: int):
        if col_idx in right_cols:
            return styles["TblCellR"]
        if col_idx in center_cols:
            return styles["TblCellC"]
        return styles["TblCellL"]

    data = [[Paragraph(f"<b>{h}</b>", hdr_style(i)) for i, h in enumerate(headers)]]
    for r in rows:
        data.append([Paragraph(str(c), cell_style(i)) for i, c in enumerate(r)])

    tbl = Table(data, colWidths=col_widths, repeatRows=1)
    tbl.setStyle(
        TableStyle(
            [
                ("BACKGROUND", (0, 0), (-1, -1), colors.white),
                ("LINEABOVE", (0, 0), (-1, 0), 1.1, INK),
                ("LINEBELOW", (0, 0), (-1, 0), 0.6, INK),
                ("LINEBELOW", (0, -1), (-1, -1), 1.1, INK),
                ("VALIGN", (0, 0), (-1, -1), "MIDDLE"),
                ("TOPPADDING", (0, 0), (-1, 0), 4.5),
                ("BOTTOMPADDING", (0, 0), (-1, 0), 4.5),
                ("TOPPADDING", (0, 1), (-1, -1), 3.6),
                ("BOTTOMPADDING", (0, 1), (-1, -1), 3.6),
                ("LEFTPADDING", (0, 0), (-1, -1), 4.0),
                ("RIGHTPADDING", (0, 0), (-1, -1), 4.0),
            ]
        )
    )
    cap_p = Paragraph(caption, styles["TblCap"])
    return KeepTogether([Spacer(1, 4.0), cap_p, Spacer(1, 2.5), tbl, Spacer(1, 6.0)])


def make_figure(img_path: Path, caption: str, styles, max_w: float = 470.0, max_h: float = 210.0):
    pil_im = PILImage.open(img_path)
    iw, ih = pil_im.size
    scale = min(max_w / iw, max_h / ih)
    im = Image(str(img_path), width=iw * scale, height=ih * scale)
    cap = Paragraph(caption, styles["Caption"])
    box = Table([[im]], colWidths=[476])
    box.setStyle(
        TableStyle(
            [
                ("BOX", (0, 0), (-1, -1), 0.5, RULE),
                ("BACKGROUND", (0, 0), (-1, -1), colors.white),
                ("ALIGN", (0, 0), (-1, -1), "CENTER"),
                ("TOPPADDING", (0, 0), (-1, -1), 4),
                ("BOTTOMPADDING", (0, 0), (-1, -1), 4),
            ]
        )
    )
    return KeepTogether([Spacer(1, 3.0), box, Spacer(1, 2.5), cap, Spacer(1, 5.5)])


def on_page(canvas, doc):
    canvas.saveState()
    w, h = A4
    if doc.page > 1:
        canvas.setStrokeColor(RULE)
        canvas.setLineWidth(0.55)
        canvas.line(20 * mm, h - 14 * mm, w - 20 * mm, h - 14 * mm)
        canvas.setFont("TNR-Bold", 8.3)
        canvas.setFillColor(SUB_INK)
        canvas.drawString(20 * mm, h - 12 * mm, "SONOMETRI V1: Penurunan Matematis DSP End-to-End dan Verifikasi Stabilitas BIBO")
        canvas.setFont("TNR-Italic", 8.3)
        canvas.drawRightString(w - 20 * mm, h - 12 * mm, "W. Anthony, STEI ITB")

    canvas.setStrokeColor(RULE)
    canvas.setLineWidth(0.55)
    canvas.line(20 * mm, 14 * mm, w - 20 * mm, 14 * mm)
    canvas.setFont("TNR", 8.2)
    canvas.setFillColor(MUTED)
    canvas.drawString(20 * mm, 10 * mm, "William Anthony (willomooi@gmail.com), School of Electrical Engineering and Informatics, Institut Teknologi Bandung")
    canvas.drawRightString(w - 20 * mm, 10 * mm, f"Halaman {doc.page}")
    canvas.restoreState()


def generate_signal_walkthrough_plot() -> Path:
    """Generate 4-panel IEEE publication-grade plot with true LaTeX math labels (zero raw underscores) and cohesive academic palette."""
    out_png = ROOT / "evidence" / "dsp_end_to_end_signal_stages.png"
    fs = 48000.0
    n_tot = 48000
    t = np.arange(n_tot) / fs

    k_cal = 10.0 ** (26.0 / 20.0)
    x_tone = (np.sqrt(2.0) / k_cal) * np.sin(2.0 * np.pi * 1000.0 * t)
    x_raw = 0.050 + 0.025 * np.sin(2.0 * np.pi * 4.0 * t) + x_tone

    b_dc = np.array([0.9995, -0.9995], dtype=np.float64)
    a_dc = np.array([1.0, -0.9995], dtype=np.float64)
    y_dc = signal.lfilter(b_dc, a_dc, x_raw)

    sos_hp14 = np.array([
        [9.983089268e-01, -1.996617854e+00, 9.983089268e-01, 1.0, -1.996616177e+00, 9.966195300e-01],
        [9.992983488e-01, -1.998596698e+00, 9.992983488e-01, 1.0, -1.998595020e+00, 9.985983757e-01],
    ], dtype=np.float64)
    x_h = signal.sosfilt(sos_hp14, y_dc)

    p_z = k_cal * x_h
    sos_aw = np.array([
        [5.913312743e-01, -1.182662549e+00, 5.913312743e-01, 1.0, -1.893870495e+00, 8.951597691e-01],
        [1.000000000e+00, -2.000000000e+00, 1.000000000e+00, 1.0, -1.994614456e+00, 9.946217070e-01],
        [1.000000000e+00,  6.520365440e-01, 6.062256460e-02, 1.0, -3.605833046e-01, 2.728878163e-02],
        [1.000000000e+00,  1.158018965e-01, 0.000000000e+00, 1.0,  4.258808623e-01, 0.000000000e+00],
    ], dtype=np.float64)
    p_a = signal.sosfilt(sos_aw, p_z)

    seg = p_z[-4096:] - np.mean(p_z[-4096:])
    w = 0.5 * (1.0 - np.cos(2.0 * np.pi * np.arange(4096) / 4095.0))
    u_fac = np.mean(w ** 2)
    X = np.fft.rfft(seg * w)
    freqs = np.fft.rfftfreq(4096, d=1.0 / fs)
    psd_pa2 = (2.0 * (np.abs(X) ** 2)) / (u_fac * (4096.0 ** 2))
    psd_db = 10.0 * np.log10(np.maximum(psd_pa2, 1e-24) / (20e-6 ** 2))

    rng = np.random.default_rng(42)
    wn = rng.normal(0.0, 20e-6 * (10.0 ** (75.0 / 20.0)), 4096)
    X_wn = np.fft.rfft((wn - np.mean(wn)) * w)
    psd_wn_db = 10.0 * np.log10(np.maximum((2.0 * (np.abs(X_wn) ** 2)) / (u_fac * (4096.0 ** 2)), 1e-24) / (20e-6 ** 2))

    fig, axs = plt.subplots(2, 2, figsize=(11.4, 6.0), dpi=220)
    fig.patch.set_facecolor("white")

    # Cohesive IEEE academic colors: Navy (#1E3A5F), Muted Crimson (#8B2635), Slate (#64748B), Muted Teal (#1F6F78)
    sl_slow = slice(int(0.50 * fs), int(0.80 * fs))
    axs[0, 0].plot(t[sl_slow] * 1000.0, x_raw[sl_slow], color="#8B2635", lw=0.8, label=r"$x[n]$ mentah (+5% DC + 4 Hz + 1 kHz)")
    axs[0, 0].axhline(0.0, color="#111827", lw=0.75, ls="--")
    axs[0, 0].set_title(r"A. Tahap 1: State $x[n]$ Mentah (DC Offset dan Rumble 4 Hz)", fontsize=9.8, fontweight="bold")
    axs[0, 0].set_xlabel("Waktu (ms)", fontsize=8.8)
    axs[0, 0].set_ylabel("Amplitudo (FS)", fontsize=8.8)
    axs[0, 0].grid(True, alpha=0.22)
    axs[0, 0].legend(fontsize=7.8, loc="upper right", frameon=True, facecolor="white", edgecolor="#CBD5E1")

    axs[0, 1].plot(t[sl_slow] * 1000.0, x_h[sl_slow], color="#1E3A5F", lw=0.8, label=r"$x_h[n]$ setelah DC Blocker dan HPF 14 Hz")
    axs[0, 1].axhline(0.0, color="#111827", lw=0.75, ls="--")
    axs[0, 1].set_title(r"B. Tahap 2: State $x_h[n]$ Bebas DC dan Infrasonik", fontsize=9.8, fontweight="bold")
    axs[0, 1].set_xlabel("Waktu (ms)", fontsize=8.8)
    axs[0, 1].set_ylabel("Amplitudo (FS)", fontsize=8.8)
    axs[0, 1].grid(True, alpha=0.22)
    axs[0, 1].legend(fontsize=7.8, loc="upper right", frameon=True, facecolor="white", edgecolor="#CBD5E1")

    sl_zoom = slice(int(0.850 * fs), int(0.855 * fs))
    t_ms = (t[sl_zoom] - t[sl_zoom.start]) * 1000.0
    axs[1, 0].plot(t_ms, p_z[sl_zoom], color="#1E3A5F", lw=1.6, label=r"$p_Z[n]$ (Pa), $L_{Z,\mathrm{eq}} = 93{,}98$ dBZ")
    axs[1, 0].plot(t_ms, p_a[sl_zoom], color="#1F6F78", lw=1.4, ls="--", label=r"$p_A[n]$ (Pa), $L_{A,\mathrm{eq}} = 93{,}98$ dBA (1 kHz)")
    axs[1, 0].set_title(r"C. Tahap 3: State Tekanan $p_Z[n]$ dan $p_A[n]$ dalam Pascal", fontsize=9.8, fontweight="bold")
    axs[1, 0].set_xlabel("Waktu Zoom (ms)", fontsize=8.8)
    axs[1, 0].set_ylabel("Tekanan (Pa)", fontsize=8.8)
    axs[1, 0].grid(True, alpha=0.22)
    axs[1, 0].legend(fontsize=7.8, loc="upper right", frameon=True, facecolor="white", edgecolor="#CBD5E1")

    mask = (freqs >= 20.0) & (freqs <= 20000.0)
    axs[1, 1].semilogx(freqs[mask], psd_db[mask], color="#1E3A5F", lw=1.4, label=r"Nada 1 kHz: $\hat{f}_{\mathrm{dom}} = 1000$ Hz (Lulus)")
    axs[1, 1].semilogx(freqs[mask], psd_wn_db[mask], color="#64748B", lw=1.0, alpha=0.85, label=r"White Noise: Prominence $< 6$ dB (UNKNOWN)")
    axs[1, 1].axvline(1000.0, color="#8B2635", lw=0.9, ls=":")
    axs[1, 1].set_ylim(-10, 105)
    axs[1, 1].set_title("D. Tahap 5: Spektrum FFT 4.096 Titik (Nada dibanding Noise)", fontsize=9.8, fontweight="bold")
    axs[1, 1].set_xlabel("Frekuensi (Hz, skala logaritmik)", fontsize=8.8)
    axs[1, 1].set_ylabel("Tingkat Spektrum (dB SPL)", fontsize=8.8)
    axs[1, 1].grid(True, which="both", alpha=0.22)
    axs[1, 1].legend(fontsize=7.6, loc="lower left", frameon=True, facecolor="white", edgecolor="#CBD5E1")

    fig.tight_layout(pad=1.25)
    fig.savefig(out_png, dpi=220, facecolor="white")
    plt.close(fig)
    return out_png


def package_overleaf_zip():
    """Bundle 1-column IEEEtran LaTeX source, IEEEtran.cls, and all 5 PNGs into one Overleaf-ready zip."""
    ieee_dir = ROOT / "docs" / "ieee_paper"
    out_zip = ROOT / "docs" / "SONOMETRI_IEEE_1Col_Overleaf.zip"
    files = [
        "SONOMETRI_DSP_IEEE.tex",
        "IEEEtran.cls",
        "01d_block_level3_internal.png",
        "03_dsp_pipeline.png",
        "dsp_end_to_end_signal_stages.png",
        "filter_stability_bode_pz.png",
        "06_storage_recovery.png",
    ]
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for fname in files:
            fpath = ieee_dir / fname
            if fpath.exists():
                zf.write(fpath, arcname=fname)
    print(f"Packaged Overleaf 1-column IEEE zip: {out_zip} ({out_zip.stat().st_size:,} bytes)")


def build_pdf():
    stab = json.loads((ROOT / "evidence" / "filter_stability_report.json").read_text(encoding="utf-8"))
    walkthrough_png = generate_signal_walkthrough_plot()
    (ROOT / "docs" / "ieee_paper" / "dsp_end_to_end_signal_stages.png").write_bytes(walkthrough_png.read_bytes())

    doc = SimpleDocTemplate(
        str(OUT_PDF),
        pagesize=A4,
        leftMargin=20 * mm,
        rightMargin=20 * mm,
        topMargin=19 * mm,
        bottomMargin=18 * mm,
        title="SONOMETRI V1: Penurunan Matematis End-to-End Pemrosesan Sinyal Akustik dan Stabilitas BIBO",
        author="William Anthony (willomooi@gmail.com), School of Electrical Engineering and Informatics, Institut Teknologi Bandung",
    )

    base = getSampleStyleSheet()
    styles = {
        "IeeeTitle": ParagraphStyle(
            "IeeeTitle", parent=base["Title"], fontName="TNR-Bold", fontSize=16.5,
            leading=21.0, textColor=INK, alignment=TA_CENTER, spaceAfter=8
        ),
        "IeeeAuthor": ParagraphStyle(
            "IeeeAuthor", parent=base["Normal"], fontName="TNR-Bold", fontSize=11.0,
            leading=14.0, textColor=INK, alignment=TA_CENTER, spaceAfter=2
        ),
        "IeeeAffil": ParagraphStyle(
            "IeeeAffil", parent=base["Normal"], fontName="TNR-Italic", fontSize=9.8,
            leading=13.0, textColor=SUB_INK, alignment=TA_CENTER, spaceAfter=1.5
        ),
        "IeeeEmail": ParagraphStyle(
            "IeeeEmail", parent=base["Normal"], fontName="TNR", fontSize=9.4,
            leading=12.5, textColor=NAVY, alignment=TA_CENTER, spaceAfter=9
        ),
        "Abstract": ParagraphStyle(
            "Abstract", parent=base["Normal"], fontName="TNR", fontSize=9.4,
            leading=13.4, textColor=INK, alignment=TA_JUSTIFY, spaceAfter=4.5
        ),
        "H1": ParagraphStyle(
            "H1", parent=base["Heading1"], fontName="TNR-Bold", fontSize=12.2,
            leading=15.5, textColor=INK, spaceBefore=10, spaceAfter=4, keepWithNext=True
        ),
        "H2": ParagraphStyle(
            "H2", parent=base["Heading2"], fontName="TNR-BoldItalic", fontSize=10.6,
            leading=14.0, textColor=NAVY, spaceBefore=7.0, spaceAfter=3, keepWithNext=True
        ),
        "Body": ParagraphStyle(
            "Body", parent=base["Normal"], fontName="TNR", fontSize=9.9,
            leading=14.0, textColor=INK, alignment=TA_JUSTIFY, spaceAfter=4.5
        ),
        "WhyBox": ParagraphStyle(
            "WhyBox", parent=base["Normal"], fontName="TNR", fontSize=9.3,
            leading=13.2, textColor=INK, alignment=TA_JUSTIFY
        ),
        "EqNum": ParagraphStyle(
            "EqNum", parent=base["Normal"], fontName="TNR", fontSize=9.6,
            textColor=INK, alignment=TA_RIGHT
        ),
        "TblCap": ParagraphStyle(
            "TblCap", parent=base["Normal"], fontName="TNR-Bold", fontSize=9.0,
            leading=12.0, textColor=INK, alignment=TA_CENTER
        ),
        "TblHdrL": ParagraphStyle(
            "TblHdrL", parent=base["Normal"], fontName="TNR-Bold", fontSize=8.6,
            leading=11.0, textColor=INK, alignment=TA_LEFT
        ),
        "TblHdrC": ParagraphStyle(
            "TblHdrC", parent=base["Normal"], fontName="TNR-Bold", fontSize=8.6,
            leading=11.0, textColor=INK, alignment=TA_CENTER
        ),
        "TblHdrR": ParagraphStyle(
            "TblHdrR", parent=base["Normal"], fontName="TNR-Bold", fontSize=8.6,
            leading=11.0, textColor=INK, alignment=TA_RIGHT
        ),
        "TblCellL": ParagraphStyle(
            "TblCellL", parent=base["Normal"], fontName="TNR", fontSize=8.5,
            leading=11.0, textColor=INK, alignment=TA_LEFT
        ),
        "TblCellC": ParagraphStyle(
            "TblCellC", parent=base["Normal"], fontName="TNR", fontSize=8.5,
            leading=11.0, textColor=INK, alignment=TA_CENTER
        ),
        "TblCellR": ParagraphStyle(
            "TblCellR", parent=base["Normal"], fontName="TNR", fontSize=8.5,
            leading=11.0, textColor=INK, alignment=TA_RIGHT
        ),
        "Caption": ParagraphStyle(
            "Caption", parent=base["Normal"], fontName="TNR-Italic", fontSize=8.8,
            leading=11.8, textColor=SUB_INK, alignment=TA_CENTER
        ),
        "Ref": ParagraphStyle(
            "Ref", parent=base["Normal"], fontName="TNR", fontSize=8.3,
            leading=10.8, textColor=INK, leftIndent=18, firstLineIndent=-18,
            spaceAfter=1.6, alignment=TA_JUSTIFY
        ),
    }

    story = []

    # =========================================================================
    # IEEE 1-COLUMN CONFERENCE HEADER + AUTHOR CREDIT BLOCK
    # =========================================================================
    story.append(
        Paragraph(
            "Penurunan Matematis End-to-End Pemrosesan Sinyal Akustik, Transisi State DSP, Manajemen Memori Dual-Core, dan Verifikasi Stabilitas BIBO pada Node Pemantauan Kebisingan Mandiri SONOMETRI V1",
            styles["IeeeTitle"],
        )
    )
    story.append(Paragraph("William Anthony", styles["IeeeAuthor"]))
    story.append(Paragraph("School of Electrical Engineering and Informatics", styles["IeeeAffil"]))
    story.append(Paragraph("Institut Teknologi Bandung, Bandung, Indonesia", styles["IeeeAffil"]))
    story.append(Paragraph("willomooi@gmail.com", styles["IeeeEmail"]))
    story.append(HRFlowable(width="100%", thickness=0.8, color=INK, spaceAfter=8))

    # Abstract & Index Terms (Zero underscores, zero em-dashes, pure Times)
    abs_tbl = Table(
        [
            [
                Paragraph(
                    "<b><i>Abstrak:</i></b> Dokumen teknis bergaya konferensi IEEE satu kolom ini menyajikan penurunan matematis lengkap dari ujung ke ujung (<i>end-to-end</i>) beserta transisi antar <i>state</i> untuk seluruh rantai pemrosesan sinyal digital (DSP) dan manajemen memori <i>dual-core</i> pada node pemantauan kebisingan lingkungan mandiri SONOMETRI V1 berbasis ESP32-S3 WROOM N16R8 dan mikrofon MEMS digital TDK INMP441 pada frekuensi cuplik <i>F</i><sub>s</sub> = 48.000 Hz. Setiap perpindahan <i>state</i> diturunkan secara aljabar langkah demi langkah: mulai dari pembacaan kata I<sup>2</sup>S 32-bit <i>r</i>[<i>n</i>], pemulihan PCM24 bertanda <i>s</i>[<i>n</i>], normalisasi skala penuh <i>x</i>[<i>n</i>], pembaruan <i>state</i> DC Blocker EMA <i>d</i>[<i>n</i>] → <i>y</i><sub>DC</sub>[<i>n</i>], filter lolos atas Butterworth orde-4 pada 14 Hz (<i>y</i><sub>DC</sub>[<i>n</i>] → <i>u</i><sub>1</sub>[<i>n</i>] → <i>x</i><sub>h</sub>[<i>n</i>]), konversi tekanan akustik Pascal <i>p</i><sub>Z</sub>[<i>n</i>] berbasis datasheet INMP441, kaskade 4 seksi biquad pembobotan-A standar IEC 61672-1:2013 (<i>p</i><sub>Z</sub>[<i>n</i>] → <i>v</i><sub>1</sub>[<i>n</i>] → <i>v</i><sub>2</sub>[<i>n</i>] → <i>v</i><sub>3</sub>[<i>n</i>] → <i>p</i><sub>A</sub>[<i>n</i>]), akumulasi energi kuadrat blok 125 ms menjadi <i>L</i><sub>A,eq,10s</sub> dan <i>L</i><sub>Z,eq,10s</sub>, hingga agregasi spektrum FFT 4.096 titik dan estimasi baterai 0 mW. Setiap keputusan desain disertai penalaran intuitif berbasis fisika akustik dan arsitektur perangkat keras. Verifikasi independen pada C++17 (15/15 lulus), Python/SciPy (15/15 lulus, galat maksimum bobot-A 0,0043 dB), dan analisis pole-zero membuktikan seluruh 14 pole kaskade berada ketat di dalam lingkaran satuan (max |<i>p</i><sub>i</sub>| = 0,9995 &lt; 1 pada float64 dan float32) sehingga stabil BIBO.",
                    styles["Abstract"],
                )
            ],
            [
                Paragraph(
                    "<b><i>Index Terms:</i></b> Acoustic DSP, A-Weighting, BIBO Stability, Bilinear Transform, Dual-Core Memory Management, ESP32-S3, FFT 4096, IEC 61672-1, INMP441, <i>L</i><sub>A,eq</sub>, <i>L</i><sub>Z,eq</sub>, Second-Order Sections (SOS).",
                    styles["Abstract"],
                )
            ],
        ],
        colWidths=[476],
    )
    abs_tbl.setStyle(
        TableStyle(
            [
                ("BACKGROUND", (0, 0), (-1, -1), TINT),
                ("LINEABOVE", (0, 0), (-1, 0), 0.7, RULE),
                ("LINEBELOW", (0, -1), (-1, -1), 0.7, RULE),
                ("TOPPADDING", (0, 0), (-1, -1), 6),
                ("BOTTOMPADDING", (0, 0), (-1, -1), 6),
                ("LEFTPADDING", (0, 0), (-1, -1), 8),
                ("RIGHTPADDING", (0, 0), (-1, -1), 8),
            ]
        )
    )
    story.append(abs_tbl)
    story.append(Spacer(1, 6))

    # =========================================================================
    # SECTION I: PENDAHULUAN & PETA TRANSISI STATE END-TO-END
    # =========================================================================
    story.append(Paragraph("I. PENDAHULUAN DAN PETA TRANSISI STATE END-TO-END", styles["H1"]))
    story.append(
        Paragraph(
            "Merancang alat ukur kebisingan lingkungan berbasis mikrokontroler bukan sekadar membaca nilai ADC lalu menghitung rata-rata aritmetika. Gelombang bunyi di udara adalah fluktuasi tekanan mikroskopik (orde 20 μPa hingga puluhan Pascal) yang harus diubah menjadi besaran logaritmik berstandar internasional (dBA dan dBZ) secara <i>real-time</i> pada prosesor tertanam berdaya rendah tanpa bergantung pada server pusat. Tabel I memetakan seluruh transisi <i>state</i> dari masukan I<sup>2</sup>S hingga rekaman akhir agar setiap rumus pada bab berikutnya dapat ditelusuri langsung ke modul pemrosesan sinyal dan penyimpanan pada firmware SONOMETRI V1.",
            styles["Body"],
        )
    )

    story.append(
        make_booktabs_table(
            "TABEL I. Peta Transisi Antar State Sinyal Digital End-to-End pada SONOMETRI V1 (<i>F</i><sub>s</sub> = 48.000 Hz)",
            ["Tahap", "State Masuk", "State Keluar", "Operasi Matematis Utama", "Acuan Teori / Standar"],
            [
                ["Tahap 1", "<i>r</i>[<i>n</i>] (int32)", "<i>s</i>[<i>n</i>] → <i>x</i>[<i>n</i>] [FS]", "Geser kanan 8 bit, bagi 2<sup>23</sup>, uji saturasi <i>c</i>[<i>n</i>]", "Nyquist; NXP UM11732; INMP441"],
                ["Tahap 2a", "<i>x</i>[<i>n</i>] [FS]", "<i>d</i>[<i>n</i>] → <i>y</i><sub>DC</sub>[<i>n</i>] [FS]", "Penaksir EMA DC (<i>R</i> = 0,9995) dan pengurangan", "Transformasi-Z; Lyons (2011)"],
                ["Tahap 2b", "<i>y</i><sub>DC</sub>[<i>n</i>] [FS]", "<i>u</i><sub>1</sub>[<i>n</i>] → <i>x</i><sub>h</sub>[<i>n</i>] [FS]", "HPF 14 Hz Butterworth orde-4 (2 SOS DF-II T)", "Bilinear; Oppenheim &amp; Schafer"],
                ["Tahap 3a", "<i>x</i><sub>h</sub>[<i>n</i>] [FS]", "<i>p</i><sub>Z</sub>[<i>n</i>] [Pa]", "Pengalian <i>K</i><sub>cal</sub> berbasis −26 dBFS", "TDK INMP441 Rev. 1.1; IEC 60942"],
                ["Tahap 3b", "<i>p</i><sub>Z</sub>[<i>n</i>] [Pa]", "<i>v</i><sub>1</sub>..<i>v</i><sub>3</sub> → <i>p</i><sub>A</sub>[<i>n</i>] [Pa]", "Kaskade 4 seksi biquad DF-II Transposed", "IEC 61672-1:2013 §5.4.6; ISO 226"],
                ["Tahap 4", "<i>p</i><sub>A</sub>[<i>n</i>], <i>p</i><sub>Z</sub>[<i>n</i>]", "<i>E</i><sub>W,m</sub> → <i>E</i><sub>acc</sub> → <i>L</i><sub>W,eq</sub>", "Akumulasi energi kuadrat 80 × 6.000 sampel", "IEC 61672-1 §3.9 &amp; §5.8"],
                ["Tahap 5", "<i>p</i><sub>Z</sub>[<i>i</i>] [Pa]", "<i>X</i>[<i>k</i>] → <i>S</i><sub>A</sub>[<i>k</i>] → <i>f</i><sub>dom</sub>", "FFT 4.096 Hann, rata-rata Welch, log-parabola", "Harris; Welch; Smith (2011)"],
            ],
            [48, 66, 94, 152, 116],
            styles,
        )
    )

    story.append(
        make_why(
            "Mengapa Frekuensi Cuplik Dipilih Tepat 48.000 Hz (Bukan 16 kHz atau 44,1 kHz)?",
            "Ada tiga alasan fisika dan komputasi sekaligus: <b>(1) Syarat Nyquist-Shannon:</b> batas atas pendengaran manusia dan standar IEC 61672-1 adalah 20 kHz, sehingga <i>F</i><sub>s</sub> harus melebihi 40 kHz (16 kHz akan memotong seluruh energi di atas 8 kHz dan merusak kurva pembobotan-A). <b>(2) Pembagian Bilangan Bulat Eksak ke Jendela IEC:</b> pada <i>F</i><sub>s</sub> = 48.000 Hz, satu blok 125 ms (konstanta waktu Fast IEC) berisi tepat <b>48.000 × 0,125 = 6.000 sampel bulat</b>, dan satu interval reguler 10 detik berisi tepat <b>80 × 6.000 = 480.000 sampel bulat</b> (pada 44,1 kHz, 0,125 s menghasilkan 5.512,5 sampel pecahan). <b>(3) Kompatibilitas Clock I<sup>2</sup>S:</b> frekuensi bit-clock <i>f</i><sub>BCLK</sub> = 64 × 48.000 = 3,072 MHz dibangkitkan presisi oleh PLL internal ESP32-S3 dan didukung langsung oleh TDK INMP441.",
            styles,
        )
    )

    story.append(
        make_figure(
            ROOT / "docs" / "diagrams" / "01d_block_level3_internal.png",
            "Gambar 1. Block Diagram Level 3 (Datapath Internal): pembagian peran Core 0 (Sampling I<sup>2</sup>S dan DSP) dengan Core 1 (Waiting Buffer, Penyimpanan 62 Hari, Web Lokal, dan Layar OLED).",
            styles,
            max_w=470.0,
            max_h=190.0,
        )
    )
    story.append(
        make_figure(
            ROOT / "docs" / "diagrams" / "03_dsp_pipeline.png",
            "Gambar 2. Flowchart alur pemrosesan sinyal suara 48 kHz secara end-to-end dari kata I<sup>2</sup>S 32-bit hingga keluaran <i>L</i><sub>Z,eq,10s</sub>, <i>L</i><sub>A,eq,10s</sub>, dan frekuensi dominan.",
            styles,
            max_w=470.0,
            max_h=190.0,
        )
    )

    # =========================================================================
    # SECTION II: TAHAP 1 (UNPACK PCM24 & NORMALISASI)
    # =========================================================================
    story.append(Paragraph("II. TAHAP 1: AKUISISI I<sup>2</sup>S 32-BIT, UNPACK PCM24, DAN NORMALISASI SKALA PENUH", styles["H1"]))
    story.append(
        make_why(
            "Mengapa Harus Digeser Kanan 8 Bit Lalu Dibagi 2<sup>23</sup> (Bukan 2<sup>24</sup>)?",
            "Periferal I<sup>2</sup>S ESP32-S3 membaca slot 32-bit standar Philips (NXP UM11732), sedangkan ADC internal INMP441 beresolusi <b>24-bit bertanda (<i>two's complement</i>)</b> yang diletakkan rata kiri pada bit 31 sampai bit 8, sementara bit 7 sampai bit 0 berisi nol. Pergeseran aritmetika ke kanan 8 bit (<i>r</i>[<i>n</i>] &gt;&gt; 8) mempertahankan bit tanda (<i>sign extension</i>) sehingga rentang bilangan bulat tepat pada <b>[−2<sup>23</sup>, +2<sup>23</sup> − 1] = [−8.388.608, +8.388.607]</b>. Pembaginya adalah <b>2<sup>23</sup></b> (bukan 2<sup>24</sup>) karena 1 bit dipakai untuk tanda positif atau negatif dan 23 bit untuk magnitudo, sehingga amplitudo penuh ternormalisasi tepat pada [−1, +1).",
            styles,
        )
    )
    story.append(
        Paragraph(
            "Dari <i>state</i> masukan kata 32-bit bertanda <i>r</i>[<i>n</i>] pada saluran kiri (pin L/R terikat ke GND), transisi menuju sampel PCM24 <i>s</i>[<i>n</i>], skala penuh ternormalisasi <i>x</i>[<i>n</i>], dan indikator saturasi <i>c</i>[<i>n</i>] dirumuskan langkah demi langkah sebagai:",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"s[n] = r[n] \gg 8 = \left\lfloor \frac{r[n]}{2^{8}} \right\rfloor \in \left[-2^{23},\; 2^{23} - 1\right]",
                r"x[n] = \frac{s[n]}{2^{23}} = \frac{s[n]}{8.388.608} \in \left[-1,\; 1 - 2^{-23}\right]",
            ],
            "1",
            styles,
            font_size=14.6,
        )
    )
    story.append(
        make_eq(
            r"c[n] = 1 \;\;\mathrm{jika}\;\; |s[n]| \geq 8.388.000 \;(\approx 120\;\mathrm{dB\;SPL}), \qquad c[n] = 0 \;\;\mathrm{selainnya}",
            "2",
            styles,
            font_size=13.8,
        )
    )
    story.append(
        Paragraph(
            "<b>Beda Fundamental dBFS dengan dB SPL:</b> Besaran <i>x</i>[<i>n</i>] hanya menyatakan fraksi terhadap batas penuh digital (0 dBFS), belum menyatakan tekanan udara nyata dalam Pascal. Apabila ada sampel yang memenuhi <i>c</i>[<i>n</i>] = 1, puncak gelombang terpotong datar (<i>clipping</i>) dan firmware segera mengaktifkan bendera saturasi tanpa memalsukan data.",
            styles["Body"],
        )
    )

    # =========================================================================
    # SECTION III: TAHAP 2 (DC BLOCKER & HPF 14 HZ)
    # =========================================================================
    story.append(
        KeepTogether(
            [
                Paragraph("III. TAHAP 2: PENURUNAN FUNGSI ALIH DC BLOCKER DAN HPF 14 HZ", styles["H1"]),
                make_why(
                    "Mengapa DC Blocker dan HPF 14 Hz Tetap Wajib Dipakai Meski Filter Bobot-A Memblokir DC?",
                    "Ada dua alasan fisika utama: <b>(1) Jalur <i>L</i><sub>Z,eq</sub> (pembobotan Z datar 20 Hz sampai 20 kHz) dan FFT 4.096 titik TIDAK melewati filter pembobotan-A.</b> Mikrofon MEMS INMP441 memiliki <i>DC offset</i> bawaan sebesar −3% sampai −8% FS. Karena −26 dBFS setara 94 dB SPL, DC offset sebesar 5% FS (−26 dBFS) langsung menimbulkan pembacaan palsu sekitar <b>94 dBZ terus-menerus bahkan di ruang kedap suara</b> serta lonjakan energi palsu pada bin rendah FFT. <b>(2) Redaman Infrasonik Angin:</b> getaran casing atau embusan angin 1 Hz sampai 10 Hz berada di bawah batas dengar 20 Hz tetapi membawa energi besar. Gabungan DC Blocker dan HPF 14 Hz meredam <b>−228,59 dB</b> di 0,001 Hz sambil menjaga deviasi jalur Z hanya <b>0,01969 dB</b> di seluruh pita datar datasheet INMP441 (60 Hz sampai 15 kHz).",
                    styles,
                ),
            ]
        )
    )

    story.append(Paragraph("A. Tahap 2a: Penurunan Aljabar Lengkap DC Blocker EMA (State <i>x</i>[<i>n</i>] → <i>d</i>[<i>n</i>] → <i>y</i><sub>DC</sub>[<i>n</i>])", styles["H2"]))
    story.append(
        Paragraph(
            "Secara intuitif, komponen DC adalah nilai rata-rata jangka panjang sinyal. Dengan menaksir rata-rata bergerak eksponensial (EMA) pada <i>state</i> <i>d</i>[<i>n</i>] memakai konstanta peluruhan sangat lambat α = 0,0005 sehingga <i>R</i> = 1 − α = 0,9995, lalu mengurangkannya dari <i>x</i>[<i>n</i>], seluruh komponen konstan (0 Hz) terhapus sedangkan bunyi AC lolos utuh (Lyons, 2011):",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"d[n] = R\,d[n-1] + (1 - R)\,x[n]",
                r"y_{\mathrm{DC}}[n] = x[n] - d[n]",
            ],
            "3",
            styles,
            font_size=14.8,
        )
    )
    story.append(
        Paragraph(
            "Menerapkan Transformasi-Z pada kedua persamaan dengan kondisi awal nol (<i>d</i>[−1] = 0) secara bertahap untuk mendapatkan fungsi alih eksak <i>H</i><sub>DC</sub>(<i>z</i>):",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"D(z) = R\,z^{-1} D(z) + (1 - R)\,X(z) \;\;\Rightarrow\;\; \frac{D(z)}{X(z)} = \frac{1 - R}{1 - R\,z^{-1}}",
                r"H_{\mathrm{DC}}(z) = \frac{Y_{\mathrm{DC}}(z)}{X(z)} = 1 - \frac{1 - R}{1 - R\,z^{-1}} = \frac{(1 - R\,z^{-1}) - (1 - R)}{1 - R\,z^{-1}} = \frac{R\,(1 - z^{-1})}{1 - R\,z^{-1}}",
            ],
            "4",
            styles,
            font_size=13.8,
        )
    )
    story.append(
        Paragraph(
            "Dengan substitusi <i>R</i> = 0,9995, diperoleh nol eksak di DC (<i>z</i> = 1 memberikan pembilang 1 − 1 = 0), pole tunggal <i>p</i><sub>1</sub> = 0,9995 &lt; 1, dan frekuensi potong −3 dB:",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            r"H_{\mathrm{DC}}(z) = \frac{0{,}9995\,(1 - z^{-1})}{1 - 0{,}9995\,z^{-1}}, \qquad f_{-3\mathrm{dB}} \approx \frac{F_s\,(1 - R)}{2\pi} = \frac{48.000 \times 0{,}0005}{2\pi} \approx 3{,}82\;\mathrm{Hz}",
            "5",
            styles,
            font_size=13.6,
        )
    )

    story.append(
        KeepTogether(
            [
                Paragraph("B. Tahap 2b: Penurunan Lengkap HPF 14 Hz Butterworth Orde-4 (<i>y</i><sub>DC</sub>[<i>n</i>] → <i>u</i><sub>1</sub>[<i>n</i>] → <i>x</i><sub>h</sub>[<i>n</i>])", styles["H2"]),
                make_why(
                    "Mengapa Memilih Butterworth Orde-4 di 14 Hz (Bukan Orde-1 atau 20 Hz)?",
                    "Filter orde-1 di 14 Hz hanya turun −20 dB/dekade sehingga pada 20 Hz masih melemahkan suara hampir −1,7 dB. Sebaliknya, <b>Butterworth orde-4</b> melandai curam <b>−80 dB/dekade</b> di bawah 14 Hz sekaligus bersifat <i>maximally flat</i> (tanpa riak): pada 20 Hz pelemahannya hanya −0,24 dB, dan pada 60 Hz (batas bawah datasheet INMP441) tepat <b>0,000 dB</b>. Proses <i>pre-warping</i> wajib dilakukan karena transformasi bilinear memampatkan sumbu frekuensi analog tak hingga ke batas Nyquist secara non-linier via Ω = 2 <i>F</i><sub>s</sub> tan(ω/2).",
                    styles,
                ),
            ]
        )
    )
    story.append(
        Paragraph(
            "<b>Langkah 1 (Pre-warping) dan Langkah 2 (Prototipe Analog Bidang-<i>s</i>):</b> Memetakan <i>f</i><sub>c</sub> = 14 Hz ke frekuensi sudut analog Ω<sub>c</sub> dan membentuk prototipe Butterworth orde-4 dengan <i>Q</i><sub>1</sub> = 1/(2 cos(3π/8)) = 0,5412 dan <i>Q</i><sub>2</sub> = 1/(2 cos(π/8)) = 1,3066 (Oppenheim &amp; Schafer, 2010):",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"\Omega_c = 2 F_s \tan\!\left(\frac{\pi f_c}{F_s}\right) = 96.000\,\tan\!\left(\frac{14\pi}{48.000}\right) \approx 87{,}9646\;\mathrm{rad/s}",
                r"H_{\mathrm{HP14}}(s) = \frac{s^{2}}{s^{2} + \frac{\Omega_c}{Q_1}s + \Omega_c^{2}} \cdot \frac{s^{2}}{s^{2} + \frac{\Omega_c}{Q_2}s + \Omega_c^{2}}",
            ],
            "6",
            styles,
            font_size=14.4,
        )
    )
    story.append(
        Paragraph(
            "<b>Langkah 3 (Substitusi Transformasi Bilinear):</b> Dengan <i>K</i> = 2 <i>F</i><sub>s</sub> = 96.000 dan <i>s</i> = <i>K</i> (1 − <i>z</i><sup>−1</sup>)/(1 + <i>z</i><sup>−1</sup>), tiap seksi orde-2 ke-<i>k</i> dinormalisasi terhadap <i>A</i><sub>0,k</sub> = <i>K</i><sup>2</sup> + (<i>K</i> Ω<sub>c</sub> / <i>Q</i><sub>k</sub>) + Ω<sub>c</sub><sup>2</sup>:",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"H_{\mathrm{HP14},k}(z) = \frac{K^{2}(1 - z^{-1})^{2}}{K^{2}(1 - z^{-1})^{2} + \frac{K\Omega_c}{Q_k}(1 - z^{-2}) + \Omega_c^{2}(1 + z^{-1})^{2}} = \frac{b_{0,k} + b_{1,k} z^{-1} + b_{2,k} z^{-2}}{1 + a_{1,k} z^{-1} + a_{2,k} z^{-2}}",
                r"b_{0,k} = b_{2,k} = \frac{K^{2}}{A_{0,k}}, \quad b_{1,k} = -\frac{2 K^{2}}{A_{0,k}}, \quad a_{1,k} = \frac{2(\Omega_c^{2} - K^{2})}{A_{0,k}}, \quad a_{2,k} = \frac{K^{2} - \frac{K\Omega_c}{Q_k} + \Omega_c^{2}}{A_{0,k}}",
            ],
            "7",
            styles,
            font_size=13.2,
        )
    )
    story.append(
        Paragraph(
            "<b>Langkah 4 (Transisi State Internal DF-II Transposed):</b> Setiap seksi biquad menyimpan tepat 2 <i>state</i> memori (<i>w</i><sub>1</sub>, <i>w</i><sub>2</sub>). Seksi 1 memetakan <i>y</i><sub>DC</sub>[<i>n</i>] ke <i>state</i> antara <i>u</i><sub>1</sub>[<i>n</i>], lalu Seksi 2 memetakan <i>u</i><sub>1</sub>[<i>n</i>] ke keluaran bersih <i>x</i><sub>h</sub>[<i>n</i>]:",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"u_1[n] = b_{0,1}\,y_{\mathrm{DC}}[n] + w_1^{(1)}[n-1], \quad w_1^{(1)}[n] = b_{1,1}\,y_{\mathrm{DC}}[n] - a_{1,1}\,u_1[n] + w_2^{(1)}[n-1], \quad w_2^{(1)}[n] = b_{2,1}\,y_{\mathrm{DC}}[n] - a_{2,1}\,u_1[n]",
                r"x_h[n] = b_{0,2}\,u_1[n] + w_1^{(2)}[n-1], \quad w_1^{(2)}[n] = b_{1,2}\,u_1[n] - a_{1,2}\,x_h[n] + w_2^{(2)}[n-1], \quad w_2^{(2)}[n] = b_{2,2}\,u_1[n] - a_{2,2}\,x_h[n]",
            ],
            "8",
            styles,
            font_size=12.6,
        )
    )

    # =========================================================================
    # SECTION IV: TAHAP 3 (SKALA PASCAL & PEMBOBOTAN A IEC 61672-1)
    # =========================================================================
    story.append(Paragraph("IV. TAHAP 3: KONVERSI PASCAL (INMP441) DAN FILTER PEMBOBOTAN-A IEC 61672-1", styles["H1"]))
    story.append(Paragraph("A. Tahap 3a: Transisi State <i>x</i><sub>h</sub>[<i>n</i>] → <i>p</i><sub>Z</sub>[<i>n</i>] dari Datasheet TDK INMP441", styles["H2"]))
    story.append(
        Paragraph(
            "Tekanan akustik referensi <i>p</i><sub>ref</sub> = 1,0 Pa RMS terhadap ambang dengar <i>p</i><sub>0</sub> = 20 μPa menghasilkan tingkat bunyi 20 log<sub>10</sub>(1,0 / 20 × 10<sup>−6</sup>) = 93,9794 dB SPL (dibulatkan 94 dB SPL). Datasheet <b>TDK INMP441</b> (Rev. 1.1) menetapkan sensitivitas nominal pabrik <b><i>S</i><sub>dBFS</sub> = −26 dBFS pada 94 dB SPL</b>. Maka rasio konversi nominal <i>K</i><sub>nom</sub> dan <i>state</i> tekanan jalur datar <i>p</i><sub>Z</sub>[<i>n</i>] diturunkan langsung sebagai:",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"x_{\mathrm{RMS}}(1\;\mathrm{Pa}) = 10^{-26/20} = 0{,}0501187\;\mathrm{FS} \;\;\Rightarrow\;\; K_{\mathrm{nom}} = \frac{1{,}0\;\mathrm{Pa}}{10^{-26/20}} = 10^{+26/20} = 19{,}952623\;\mathrm{Pa/FS}",
                r"K_{\mathrm{cal}} = K_{\mathrm{nom}} \cdot 10^{\Delta_{\mathrm{cal}}/20}, \qquad p_Z[n] = K_{\mathrm{cal}}\,x_h[n]\;\;[\mathrm{Pa}]",
            ],
            "9",
            styles,
            font_size=13.6,
        )
    )
    story.append(
        Paragraph(
            "Tiga besaran dipisahkan secara tegas: (1) sensitivitas nominal pabrik (−26 dBFS), (2) offset kalibrasi fisik Δ<sub>cal</sub> [dB] hasil pembandingan dengan kalibrator akustik IEC 60942 atau SLM acuan yang disimpan di NVS (default 0,0 dB jika belum dikalibrasi fisik), dan (3) faktor kalibrasi efektif <i>K</i><sub>cal</sub> [Pa/FS]. SONOMETRI tidak pernah mengklaim autokalibrasi dari suara lingkungan.",
            styles["Body"],
        )
    )

    story.append(Paragraph("B. Tahap 3b: Penurunan Filter Pembobotan-A IEC 61672-1 dan Transisi 4-SOS (<i>p</i><sub>Z</sub>[<i>n</i>] → <i>p</i><sub>A</sub>[<i>n</i>])", styles["H2"]))
    story.append(
        make_why(
            "Mengapa Ada Pembobotan-A dan Mengapa Dipecah Menjadi 4 Seksi Biquad SOS (Bukan 1 Polinomial)?",
            "<b>(1) Alasan Psikoakustik (ISO 226):</b> Telinga manusia jauh kurang peka pada frekuensi rendah (misal 63 Hz diredam −26,2 dB) dibanding 1 kHz sampai 5 kHz, sehingga standar IEC 61672-1 menetapkan kurva pembobotan-A agar angka dBA mencerminkan persepsi telinga. <b>(2) Alasan Numerik FPU ESP32-S3:</b> Jika filter orde tinggi ditulis sebagai satu persamaan polinomial langsung (<i>Direct Form</i>), pembulatan koefisien <i>float32</i> (24-bit mantissa) menggeser akar polinomial secara ekstrem dan dapat melempar pole keluar lingkaran satuan |<i>z</i>| &gt; 1 (filter berosilasi liar). Memfaktorkannya ke <b>4 seksi orde-2 kaskade (SOS)</b> mengisolasi setiap pasang pole agar tetap stabil ketat pada <i>float32</i> (Proakis &amp; Manolakis, 2007).",
            styles,
        )
    )
    story.append(
        Paragraph(
            "Standar <b>IEC 61672-1:2013 Pasal 5.4.6 dan Annex E</b> menetapkan fungsi alih analog kontinu <i>H</i><sub>A</sub>(<i>s</i>) dari empat frekuensi pole standar <i>f</i><sub>1</sub> = 20,598997 Hz, <i>f</i><sub>2</sub> = 107,65265 Hz, <i>f</i><sub>3</sub> = 737,86223 Hz, dan <i>f</i><sub>4</sub> = 12.194,217 Hz (ω<sub>i</sub> = 2π<i>f</i><sub>i</sub>, normalisasi 0 dB di 1 kHz: <i>K</i><sub>A</sub> = 10<sup>+2/20</sup> = 1,2589254):",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"H_A(s) = \frac{K_A\,\omega_4^{2}\,s^{4}}{(s + \omega_1)^{2}\,(s + \omega_2)\,(s + \omega_3)\,(s + \omega_4)^{2}}",
                r"R_A(f) = \frac{f_4^{2}\,f^{4}}{\left(f^{2}+f_1^{2}\right)\sqrt{\left(f^{2}+f_2^{2}\right)\left(f^{2}+f_3^{2}\right)}\left(f^{2}+f_4^{2}\right)}, \qquad A(f) = 20\log_{10}\!\left(R_A(f)\right) + 2{,}00\;\mathrm{dB}",
            ],
            "10",
            styles,
            font_size=13.6,
        )
    )
    story.append(
        Paragraph(
            "Diskretisasi pada <i>F</i><sub>s</sub> = 48.000 Hz menjadi 4 seksi SOS membentuk rantai transisi <i>state</i> berantai <i>v</i><sub>0</sub>[<i>n</i>] = <i>p</i><sub>Z</sub>[<i>n</i>] menuju <i>v</i><sub>1</sub>[<i>n</i>], <i>v</i><sub>2</sub>[<i>n</i>], <i>v</i><sub>3</sub>[<i>n</i>], hingga keluaran akhir <i>v</i><sub>4</sub>[<i>n</i>] = <i>p</i><sub>A</sub>[<i>n</i>]:",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"H_A(z) = \prod_{k=1}^{4} \frac{b_{0,k} + b_{1,k} z^{-1} + b_{2,k} z^{-2}}{1 + a_{1,k} z^{-1} + a_{2,k} z^{-2}}, \qquad v_0[n] = p_Z[n], \quad p_A[n] = v_4[n]",
                r"v_k[n] = b_{0,k}\,v_{k-1}[n] + w_{1,A}^{(k)}[n-1], \quad w_{1,A}^{(k)}[n] = b_{1,k}\,v_{k-1}[n] - a_{1,k}\,v_k[n] + w_{2,A}^{(k)}[n-1], \quad w_{2,A}^{(k)}[n] = b_{2,k}\,v_{k-1}[n] - a_{2,k}\,v_k[n]",
            ],
            "11",
            styles,
            font_size=12.6,
        )
    )
    story.append(
        make_booktabs_table(
            "TABEL II. Koefisien Seksi Biquad SOS Aktual pada Modul DSP Firmware (<i>F</i><sub>s</sub> = 48.000 Hz)",
            ["Seksi SOS", "<i>b</i><sub>0</sub>", "<i>b</i><sub>1</sub>", "<i>b</i><sub>2</sub>", "<i>a</i><sub>1</sub>", "<i>a</i><sub>2</sub>", "Peran Fisik / Letak Pole"],
            [
                ["HPF14-1", "0,9983089", "−1,9966179", "0,9983089", "−1,9966162", "0,9966195", "Butterworth 14 Hz (<i>Q</i><sub>1</sub> = 0,541)"],
                ["HPF14-2", "0,9992983", "−1,9985967", "0,9992983", "−1,9985950", "0,9985984", "Butterworth 14 Hz (<i>Q</i><sub>2</sub> = 1,307)"],
                ["IEC-A SOS1", "0,5913313", "−1,1826625", "0,5913313", "−1,8938705", "0,8951598", "Pole <i>f</i><sub>2</sub> (107,7 Hz) &amp; <i>f</i><sub>3</sub> (737,9 Hz)"],
                ["IEC-A SOS2", "1,0000000", "−2,0000000", "1,0000000", "−1,9946145", "0,9946217", "Pole ganda <i>f</i><sub>1</sub> (20,6 Hz)"],
                ["IEC-A SOS3", "1,0000000", "0,6520365", "0,0606226", "−0,3605833", "0,0272888", "Pole ganda <i>f</i><sub>4</sub> (12.194 Hz)"],
                ["IEC-A SOS4", "1,0000000", "0,1158019", "0,0000000", "0,4258809", "0,0000000", "Kompensasi warping Nyquist"],
            ],
            [62, 54, 58, 54, 58, 54, 136],
            styles,
            right_cols=[1, 2, 3, 4, 5],
        )
    )

    # =========================================================================
    # SECTION V: TAHAP 4 (INTEGRASI ENERGI 125 MS KE 10 DETIK)
    # =========================================================================
    story.append(
        KeepTogether(
            [
                Paragraph("V. TAHAP 4: INTEGRASI ENERGI 125 MS KE 10 DETIK (<i>L</i><sub>A,eq</sub>, <i>L</i><sub>Z,eq</sub>, DAN <i>L</i><sub>AF</sub>)", styles["H1"]),
                make_why(
                    "Mengapa Tidak Boleh Merata-Ratakan Angka dB ((60 + 70)/2 Bukan 65 dB, Melainkan 67,40 dB)?",
                    "Skala desibel bersifat <b>logaritmik</b> terhadap daya (energi akustik sebanding dengan kuadrat tekanan <i>p</i><sup>2</sup>). Kenaikan +10 dB berarti energi bunyi meningkat tepat <b>10 kali lipat</b>. Jika 5 detik pertama berlevel 60 dB (energi relatif 10<sup>6</sup>) dan 5 detik berikutnya berlevel 70 dB (energi relatif 10<sup>7</sup>), rata-rata energi sebenarnya adalah (10<sup>6</sup> + 10<sup>7</sup>)/2 = 5,5 × 10<sup>6</sup>, sehingga <i>L</i><sub>eq</sub> = 10 log<sub>10</sub>(5,5 × 10<sup>6</sup>) = <b>67,40 dB</b>, bukan 65,00 dB. Merata-ratakan angka dB langsung akan selalu meremehkan kebisingan kendaraan yang melintas sesaat.",
                    styles,
                ),
            ]
        )
    )
    story.append(
        Paragraph(
            "Sesuai <b>IEC 61672-1 Pasal 3.9</b>, energi kuadrat <i>E</i><sub>W,m</sub> dari tiap blok 125 ms (<i>N</i><sub>m</sub> = 6.000 sampel) ditambahkan secara berantai ke <i>state</i> akumulator <i>double</i> 64-bit lintas <i>m</i> = 1 sampai <i>M</i> = 80 blok (total <i>N</i><sub>acc</sub> = 480.000 sampel), lalu dikonversi ke tingkat bunyi ekivalen:",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"E_{W,m} = \sum_{n=0}^{N_m - 1} p_W^{2}[n]\;\;[\mathrm{Pa}^{2}], \qquad E_{W,\mathrm{acc}}^{(m)} = E_{W,\mathrm{acc}}^{(m-1)} + E_{W,m}, \qquad N_{\mathrm{acc}}^{(m)} = N_{\mathrm{acc}}^{(m-1)} + N_m",
                r"L_{W,\mathrm{eq},T} = 10\log_{10}\!\left(\frac{E_{W,\mathrm{acc}}^{(M)}}{N_{\mathrm{acc}}^{(M)}\,p_0^{2}}\right), \qquad p_0 = 20\;\mu\mathrm{Pa}, \quad W \in \{A, Z\}",
            ],
            "12",
            styles,
            font_size=13.4,
        )
    )
    story.append(
        Paragraph(
            "<b><i>L</i><sub>A,eq,125ms</sub> dibanding Pembobotan Waktu Eksponensial Fast (<i>L</i><sub>AF</sub>):</b> <i>L</i><sub>A,eq,125ms</sub> adalah rata-rata energi seragam blok 6.000 sampel, sedangkan <b><i>L</i><sub>AF</sub></b> (IEC 61672-1 Pasal 5.8, konstanta waktu τ<sub>F</sub> = 0,125 s) memperbarui <i>state</i> energi eksponensial pada setiap sampel:",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"\alpha_F = 1 - \exp\!\left(-\frac{1}{\tau_F\,F_s}\right) = 1 - e^{-1/6000} \approx 1{,}666528 \times 10^{-4}",
                r"E_F[n] = (1 - \alpha_F)\,E_F[n-1] + \alpha_F\,p_A^{2}[n], \qquad L_{AF}[n] = 10\log_{10}\!\left(\frac{E_F[n]}{p_0^{2}}\right)",
            ],
            "13",
            styles,
            font_size=14.0,
        )
    )
    story.append(
        Paragraph(
            "<b>Aturan Interval Parsial Tanpa Zero-Fill:</b> Jika pengukuran terhenti di tengah interval (misal 3,5 detik = 168.000 sampel), Persamaan (12) tetap membagi dengan <b><i>N</i><sub>acc</sub> aktual = 168.000</b> (bukan 480.000) dan menandai bendera interval parsial. Mengisi sisa 312.000 sampel dengan angka nol palsu dilarang keras karena akan menjatuhkan hasil sebesar 10 log<sub>10</sub>(168/480) = −4,56 dB secara keliru.",
            styles["Body"],
        )
    )

    # =========================================================================
    # SECTION VI: TAHAP 5 (FFT 4096 & FREKUENSI DOMINAN 10 DETIK)
    # =========================================================================
    story.append(
        KeepTogether(
            [
                Paragraph("VI. TAHAP 5: ANALISIS SPEKTRUM FFT 4.096 DAN FREKUENSI DOMINAN 10 DETIK", styles["H1"]),
                make_why(
                    "Mengapa Mengagregasi Spektrum 10 Detik (Bukan Rata-Rata Hz) dan Keluaran UNKNOWN (Bukan 0 Hz)?",
                    "<b>(1) Jebakan Rata-Rata Hz:</b> Jika 5 detik pertama terdengar klakson 1.000 Hz dan 5 detik berikutnya sirene 5.000 Hz, merata-ratakan angka Hz menghasilkan <b>3.000 Hz palsu</b> yang tidak pernah berbunyi. Dengan menjumlahkan <b>energi spektrum per bin (metode Welch)</b> selama 10 detik, kedua puncak tetap terpisah utuh dan nada berenergi terbesar yang terpilih. <b>(2) Kejujuran pada White/Pink Noise:</b> Derau pita lebar tidak memiliki satu nada tunggal; melaporkan <b>0 Hz</b> adalah kesalahan ilmiah sehingga sistem wajib mengeluarkan sentinel <b>UNKNOWN (0xFFFF)</b>.",
                    styles,
                ),
            ]
        )
    )
    story.append(
        Paragraph(
            "<b>Langkah 1 (Jendela Hann dan Pembuangan Mean Blok):</b> Pada <i>N</i><sub>FFT</sub> = 4.096 dan <i>F</i><sub>s</sub> = 48.000 Hz, resolusi grid adalah Δ<i>f</i> = 11,71875 Hz/bin. Jendela Hann meredam <i>sidelobe</i> hingga −31,5 dB dengan faktor daya koheren <i>U</i> = 0,375 (Harris, 1978):",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"w[i] = \frac{1}{2}\!\left(1 - \cos\!\frac{2\pi i}{N_{\mathrm{FFT}} - 1}\right), \qquad U = \frac{1}{N_{\mathrm{FFT}}}\sum_{i=0}^{N_{\mathrm{FFT}}-1} w^{2}[i] \approx 0{,}375",
                r"\tilde{p}_Z[i] = \left(p_Z[i] - \bar{p}_Z\right) w[i], \qquad \bar{p}_Z = \frac{1}{N_{\mathrm{FFT}}}\sum_{i=0}^{N_{\mathrm{FFT}}-1} p_Z[i]",
            ],
            "14",
            styles,
            font_size=14.0,
        )
    )
    story.append(
        Paragraph(
            "<b>Langkah 2 (DFT Satu Sisi, State Akumulasi Welch 10 Detik, dan Pembobotan-A Per Bin):</b>",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"X^{(m)}[k] = \sum_{i=0}^{N_{\mathrm{FFT}}-1} \tilde{p}_Z^{(m)}[i]\,e^{-j2\pi k i / N_{\mathrm{FFT}}}, \qquad P_{\mathrm{bin}}^{(m)}[k] = \frac{2\,\left|X^{(m)}[k]\right|^{2}}{U\,N_{\mathrm{FFT}}^{2}}",
                r"P_{\mathrm{acc}}^{(m)}[k] = P_{\mathrm{acc}}^{(m-1)}[k] + P_{\mathrm{bin}}^{(m)}[k], \qquad \bar{P}_{10\mathrm{s}}[k] = \frac{P_{\mathrm{acc}}^{(K)}[k]}{K}, \qquad S_A[k] = \bar{P}_{10\mathrm{s}}[k]\cdot 10^{A(k\Delta f)/10}",
            ],
            "15",
            styles,
            font_size=13.2,
        )
    )
    story.append(
        Paragraph(
            "<b>Langkah 3 (Gerbang Prominence dan Penurunan Kalkulus Interpolasi Parabolik 3-Titik):</b> Cari puncak <i>k</i><sup>*</sup> = argmax <i>S</i><sub>A</sub>[<i>k</i>] pada rentang 20 Hz sampai 20 kHz (<i>k</i> = 2, ..., 1706). Jika Prom<sub>dB</sub> ≥ 6,0 dB dan puncak ≥ 25 dB SPL, pasangkan parabola <i>g</i>(δ) = <i>a</i>δ<sup>2</sup> + <i>b</i>δ + <i>c</i> melalui (−1, α), (0, β), (+1, γ) dengan α = ln <i>S</i><sub>A</sub>[<i>k</i><sup>*</sup>−1], β = ln <i>S</i><sub>A</sub>[<i>k</i><sup>*</sup>], γ = ln <i>S</i><sub>A</sub>[<i>k</i><sup>*</sup>+1]. Dari syarat stasioner <i>g</i>'(δ) = 2<i>a</i>δ + <i>b</i> = 0 (Smith, 2011):",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"\mathrm{Prom}_{\mathrm{dB}} = 10\log_{10}\!\left(\frac{S_A[k^{*}]}{\mathrm{median}_{k \in [2,\,1706]}\,S_A[k] + 10^{-24}}\right)",
                r"g'(\delta) = 2a\delta + b = 0 \;\;\Rightarrow\;\; \delta = -\frac{b}{2a} = \frac{1}{2}\,\frac{\alpha - \gamma}{\alpha - 2\beta + \gamma} \in [-0{,}5,\; +0{,}5]",
                r"\hat{f}_{\mathrm{dom}} = \mathrm{round}\!\left((k^{*} + \delta)\,\Delta f\right)\;\mathrm{Hz} \quad (\mathrm{atau}\;\mathrm{UNKNOWN}\;65535\;\mathrm{bila\;gagal\;gerbang})",
            ],
            "16",
            styles,
            font_size=13.4,
        )
    )

    story.append(
        make_figure(
            walkthrough_png,
            "Gambar 3. Simulasi end-to-end sinyal uji nyata (nada 1 kHz 1 Pa RMS ditambah DC offset +5% FS dan derau angin 4 Hz) melewati seluruh transisi state DSP SONOMETRI V1 hingga spektrum FFT 4.096 titik.",
            styles,
            max_w=470.0,
            max_h=235.0,
        )
    )

    # =========================================================================
    # SECTION VII: STABILITAS BIBO & ESTIMASI BATERAI 0 mW
    # =========================================================================
    story.append(Paragraph("VII. BUKTI STABILITAS BIBO (FLOAT64 DAN FLOAT32) SERTA ESTIMASI BATERAI 0 mW", styles["H1"]))
    story.append(
        Paragraph(
            "Suatu sistem LTI diskret kausal bersifat <b>stabil BIBO</b> jika dan hanya jika respons impulsnya terjumlah mutlak, yang ekuivalen dengan seluruh pole fungsi alih berada ketat di dalam lingkaran satuan |<i>z</i>| = 1 (Oppenheim &amp; Schafer, 2010):",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"\sum_{n=0}^{\infty} |h[n]| < \infty \;\;\Leftrightarrow\;\; |p_i| < 1 \quad \forall i",
                r"H_{\mathrm{total},A}(z) = K_{\mathrm{cal}}\,H_{\mathrm{DC}}(z)\,H_{\mathrm{HP14}}(z)\prod_{k=1}^{4} H_{A,k}(z)",
            ],
            "17",
            styles,
            font_size=14.4,
        )
    )
    story.append(
        Paragraph(
            "Pengujian numerik otomatis membuktikan seluruh 14 pole kaskade tetap berada ketat di dalam lingkaran satuan baik pada presisi ganda <i>float64</i> maupun kuantisasi FPU ESP32-S3 <b>float32</b>, dengan ekor impuls 100 ms meluruh hingga orde 10<sup>−24</sup> sampai 10<sup>−42</sup> (Tabel III dan Gambar 4):",
            styles["Body"],
        )
    )

    stage_labels = {
        "DC_BLOCKER_EMA": "DC Blocker EMA (Orde-1)",
        "HPF14_BUTTERWORTH_4TH": "HPF 14 Hz Butterworth Orde-4",
        "IEC61672_A_WEIGHT_4SOS": "IEC 61672-1 Bobot-A (4 SOS)",
        "CASCADE_Z_PATH_DC_HPF14": "Kaskade Jalur Z (DC + HPF14)",
        "CASCADE_A_PATH_DC_HPF14_AW": "Kaskade Jalur A (DC + HPF14 + A)",
    }
    stab_rows = []
    for st in stab["stages"]:
        tail_val = st["impulse_tail_100ms_peak_f32"]
        mant, exp_s = f"{tail_val:.2e}".split("e")
        exp_i = int(exp_s)
        exp_fmt = f"−{abs(exp_i)}" if exp_i < 0 else str(exp_i)
        tail_fmt = f"{mant.replace('.', ',')} × 10<sup>{exp_fmt}</sup>"
        stab_rows.append(
            [
                stage_labels.get(st["stage"], st["stage"]),
                str(st["sos_sections"]),
                str(st["num_poles"]),
                f"{st['max_pole_radius_f64']:.7f}".replace(".", ","),
                f"{st['max_pole_radius_f32']:.7f}".replace(".", ","),
                f"{st['stability_margin_f32']:.7f}".replace(".", ","),
                tail_fmt,
                "BIBO STABIL" if st["bibo_stable"] else "GAGAL",
            ]
        )
    story.append(
        make_booktabs_table(
            "TABEL III. Hasil Verifikasi Stabilitas BIBO Pole-Zero pada Presisi float64 dan float32 ESP32-S3",
            ["Tahap / Kaskade", "SOS", "Pole", "max|<i>p</i>| f64", "max|<i>p</i>| f32", "Margin f32", "Ekor 100 ms", "Status"],
            stab_rows,
            [134, 28, 28, 54, 54, 54, 62, 62],
            styles,
            center_cols=[1, 2, 7],
            right_cols=[3, 4, 5, 6],
        )
    )

    story.append(
        make_figure(
            ROOT / "evidence" / "filter_stability_bode_pz.png",
            "Gambar 4. Peta Pole-Zero seluruh 14 pole kaskade di dalam lingkaran satuan |<i>z</i>| = 1 (kiri) serta kurva respons magnitudo Jalur Z dan Jalur A total dibandingkan terhadap pita datar datasheet INMP441 (60 Hz sampai 15 kHz) dan kurva analitik IEC 61672-1 (kanan).",
            styles,
            max_w=470.0,
            max_h=205.0,
        )
    )

    story.append(
        make_why(
            "Mengapa Estimasi Baterai Powerbank USB 5 V Memakai Integrasi Energi Software 0 mW?",
            "Powerbank USB standar menggunakan konverter <i>DC-DC boost</i> internal yang menjaga tegangan keluaran <b>datar di sekitar 5,0 V dari 100% sampai mendekati 1%</b> lalu mati mendadak. Artinya, membaca tegangan 5 V tidak dapat membedakan baterai penuh dengan hampir habis. Tanpa menambah IC sensor yang memakan daya tambahan, ESP32-S3 mengintegrasikan daya sesuai subsistem yang aktif (Audio/DSP 0,55 W, Wi-Fi 0,35 W, Kamera 0,30 W, OLED 0,05 W, SD 0,05 W) ke NVS dengan beban daya parasit <b>0 mW</b>:",
            styles,
        )
    )
    story.append(
        make_eq(
            [
                r"E_{\mathrm{used}}^{(j)} = E_{\mathrm{used}}^{(j-1)} + P_{\mathrm{mode},j}\,\frac{\Delta t_j}{3.600.000}\;\;[\mathrm{Wh}]",
                r"\mathrm{SoC}_{\mathrm{est}} = 100 \times \left(1 - \frac{E_{\mathrm{used}}}{E_{\mathrm{usable}}}\right)\;\%",
            ],
            "18",
            styles,
            font_size=14.4,
        )
    )

    # =========================================================================
    # SECTION VIII: MANAJEMEN MEMORI DUAL-CORE & PENYIMPANAN 62 HARI
    # =========================================================================
    story.append(Paragraph("VIII. MANAJEMEN MEMORI DUAL-CORE (DRAM, PSRAM, LITTLEFS 62 HARI, NVS, DAN SD)", styles["H1"]))
    story.append(
        make_why(
            "Mengapa Core 0 Dilarang Melakukan Alokasi Dinamis atau Menulis Flash/SD Secara Langsung?",
            "Pada ESP32-S3, operasi tulis SPI Flash (LittleFS) atau latensi kartu microSD dapat menahan eksekusi selama <b>10 sampai 100 milidetik</b>, sedangkan DMA I<sup>2</sup>S menghasilkan 480 sampel baru setiap <b>10 milidetik</b>. Apabila tugas audio Core 0 ikut menulis Flash atau mengalokasikan memori dinamis berulang kali, akan terjadi <i>buffer overrun</i> (sampel suara hilang) dan fragmentasi <i>heap</i>. Solusinya: seluruh buffer DSP dan FFT dialokasikan statis sekali saat boot, Core 0 mendorong rekaman 10 detik ke <b>Waiting Buffer FreeRTOS 32-slot</b> (320 detik cadangan), dan <b>Core 1</b> menulis ke Flash dan microSD secara asinkron tanpa pernah menghentikan sampling suara.",
            styles,
        )
    )
    story.append(
        make_booktabs_table(
            "TABEL IV. Peta Manajemen Memori Dual-Core Aktual pada ESP32-S3 WROOM N16R8",
            ["Tingkat Memori", "Kapasitas dan Alokasi Aktual", "Isi Data dan Kebijakan Manajemen"],
            [
                ["Internal DRAM", "91.060 B / 327.680 B (27% terpakai; 236.620 B bebas)", "DMA I<sup>2</sup>S stereo (8 × 480 frame), state biquad SOS, buffer kerja FFT 4.096, FreeRTOS Queue 32-slot"],
                ["OPI PSRAM Eksternal", "8 MiB Octal PSRAM (alokasi SPIRAM statis)", "Buffer kamera QVGA OV5640, tabel jendela Hann 4.096, akumulator PSD 10 s, trace RAM 125 ms (240 blok = 30 s)"],
                ["NVS Non-Volatile", "20 KiB (partisi NVS alamat 0x9000)", "Nomor sesi boot monotonik, kursor indeks rekaman dan sinkronisasi SD (anti duplikat), profil mic, offset kalibrasi, Wh baterai"],
                ["LittleFS Primer (Flash)", "9,875 MiB partisi (8,676 MiB kapasitas bersih)", "Ring-buffer biner SNM1 v1 (8.928 paket × 884 B = 7,527 MiB untuk 62 hari, margin +1,149 MiB); larangan auto-format"],
                ["microSDHC (Opsional)", "32 GB FAT32 (slot onboard SDMMC 1-bit)", "Salinan asinkron ter-deduplikasi dari LittleFS berdasarkan pasangan ID sesi boot dan ID rekaman; tahan kartu lepas/penuh"],
            ],
            [92, 134, 250],
            styles,
        )
    )
    story.append(
        Paragraph(
            "<b>Penurunan Anggaran Penyimpanan Biner 62 Hari (Format Eksplisit SNM1 v1):</b> Setiap rekaman 10 detik dikemas <i>little-endian</i> tanpa bergantung pada perataan memori struktur C sebesar 14 byte (stempel waktu 32-bit 4 B, <i>L</i><sub>A,eq</sub> dan <i>L</i><sub>Z,eq</sub> 16-bit centi-dB 4 B, frekuensi dominan 16-bit 2 B, jumlah sampel 24-bit 3 B, bendera status 8-bit 1 B), dikumpulkan 60 rekaman per paket (10 menit) ditambah header 40 B dan CRC32 4 B:",
            styles["Body"],
        )
    )
    story.append(
        make_eq(
            [
                r"N_{\mathrm{rec},62\mathrm{d}} = \frac{62 \times 86.400}{10} = 535.680\;\mathrm{rekaman}, \qquad S_{\mathrm{chunk}} = 40 + 60 \times 14 + 4 = 884\;\mathrm{B}",
                r"S_{\mathrm{total},62\mathrm{d}} = \frac{535.680}{60} \times 884 = 8.928 \times 884 = 7.892.352\;\mathrm{B} = 7{,}527\;\mathrm{MiB} < 8{,}676\;\mathrm{MiB}",
            ],
            "19",
            styles,
            font_size=13.6,
        )
    )
    story.append(
        make_figure(
            ROOT / "docs" / "diagrams" / "06_storage_recovery.png",
            "Gambar 5. Block Diagram Penyimpanan (Datapath Memori 62 Hari): alur Sampling menuju Waiting Buffer RAM, penyimpanan primer LittleFS terverifikasi CRC32, salinan microSD, dan ekspor CSV.",
            styles,
            max_w=470.0,
            max_h=190.0,
        )
    )

    # =========================================================================
    # SECTION IX: RINGKASAN VERIFIKASI & BATAS KLAIM ILMIAH
    # =========================================================================
    sec9_tbl = make_booktabs_table(
        "TABEL V. Matriks Verifikasi Kuantitatif Lintas Lapisan SONOMETRI V1",
        ["Lapisan Verifikasi", "Metode / Instrumen Uji", "Hasil Terukur Aktual", "Status"],
        [
            ["Unit Test C++17", "Suite uji firmware C++17", "15/15 lulus: 1 Pa = 93,98 dB, −6,02 dB, 67,40 dB, parsial 80,00 dB, white/pink = UNKNOWN, CRC32 884 B", "LULUS"],
            ["Verifikator SciPy", "Pembanding independen Python/SciPy", "15/15 lulus: galat maks bobot-A 0,0043 dB; galat nada 1 / 2,5 / 5 kHz ≤ 0,18 Hz", "LULUS"],
            ["Stabilitas Pole-Zero", "Analisis akar polinomial f64 &amp; f32", "14/14 pole |<i>p</i>| ≤ 0,9995 &lt; 1; deviasi Z 0,0197 dB &amp; galat A kaskade 0,0240 dB", "LULUS"],
            ["Simulasi Storage 62d", "Replay ketahanan 62 hari", "536.880 rekaman (7,53 MiB di LittleFS 8,68 MiB), 4 restart, 800 fault SD, 0 duplikat ID", "LULUS"],
            ["Kompilasi &amp; Upload", "Target ESP32-S3 (UART COM13)", "1.106.655 B (35% flash), hash terverifikasi, boot live stabil (no auto-format aktif)", "LULUS"],
            ["SLM Acuan &amp; IP54", "Uji akustik fisik &amp; casing", "Belum diuji fisik; verifikasi DSP digital BUKAN sertifikasi SLM Class 1/2 resmi", "BELUM DIUJI"],
        ],
        [92, 128, 200, 56],
        styles,
        center_cols=[3],
    )
    story.append(
        KeepTogether(
            [
                Paragraph("IX. RINGKASAN VERIFIKASI KUANTITATIF DAN BATAS KLAIM STANDAR", styles["H1"]),
                sec9_tbl,
            ]
        )
    )
    story.append(
        make_why(
            "Batas Klaim Ilmiah: Mengapa Galat DSP 0,024 dB Belum Otomatis Berarti SLM Class 1/2?",
            "Meskipun galat matematis filter digital SONOMETRI (<b>0,0043 dB</b> murni dan <b>0,0240 dB</b> setelah kaskade DC Blocker dan HPF 14 Hz pada pita datar 60 Hz sampai 15 kHz) jauh di bawah toleransi elektrikal IEC 61672-1, sertifikasi SLM Class 1/2 menurut <b>IEC 61672-2/-3</b> mewajibkan uji elektro-akustik ruang anekoik penuh (respons arah kapsul, drift suhu dan kelembapan, serta imunitas EMC IEC 61326-1). Secara akademis, SONOMETRI mengklaim <b>verifikasi matematis DSP dan prototipe PoC terverifikasi</b>.",
            styles,
        )
    )

    # =========================================================================
    # REFERENCES (IEEE STYLE, UNIFIED TIMES, ZERO EM-DASH, ZERO UNDERSCORES)
    # =========================================================================
    story.append(Paragraph("REFERENSI", styles["H1"]))
    refs = [
        "[1] <b>IEC 61672-1:2013</b>, <i>Electroacoustics: Sound level meters, Part 1: Specifications</i>, International Electrotechnical Commission, Geneva, Switzerland. (Pembobotan A/C/Z Pasal 5.4.6 &amp; Annex E, konstanta waktu Fast 125 ms Pasal 5.8, definisi <i>L</i><sub>eq,T</sub> Pasal 3.9). https://webstore.iec.ch/en/publication/5708",
        "[2] <b>IEC 61672-2:2013 &amp; IEC 61672-3:2013</b>, <i>Electroacoustics: Sound level meters, Part 2: Pattern evaluation tests; Part 3: Periodic tests</i>, International Electrotechnical Commission. https://webstore.iec.ch/en/publication/60360",
        "[3] <b>IEC 60942:2017</b>, <i>Electroacoustics: Sound calibrators</i>, International Electrotechnical Commission. (Kalibrator akustik 94 dB / 114 dB SPL pada 1 kHz untuk kalibrasi offset Δ<sub>cal</sub>). https://webstore.iec.ch/en/publication/30045",
        "[4] <b>IEC 60529:1989+AMD1:1999+AMD2:2013</b>, <i>Degrees of protection provided by enclosures (IP Code)</i>, International Electrotechnical Commission. https://webstore.iec.ch/en/publication/2452",
        "[5] <b>TDK InvenSense</b>, <i>INMP441 Omnidirectional Microphone with Bottom Port and I<sup>2</sup>S Digital Output, Datasheet Rev. 1.1</i>, 2014. (Sensitivitas −26 dBFS pada 94 dB SPL / 1 Pa RMS, pita datar 60 Hz sampai 15 kHz, format I<sup>2</sup>S 24-bit two's complement, SNR 61 dBA).",
        "[6] <b>NXP Semiconductors</b>, <i>UM11732: I<sup>2</sup>S Bus Specification</i>, 2022. https://www.nxp.com/docs/en/user-manual/UM11732.pdf",
        "[7] <b>Espressif Systems</b>, <i>ESP32-S3 Series Datasheet and ESP-IDF Programming Guide (I<sup>2</sup>S Standard Mode and SDMMC Host Driver)</i>, 2024. https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/",
        "[8] <b>A. V. Oppenheim and R. W. Schafer</b>, <i>Discrete-Time Signal Processing</i>, 3rd ed., Upper Saddle River, NJ, USA: Pearson Prentice Hall, 2010. (Teorema sampling Nyquist-Shannon, Transformasi-Z, Butterworth, transformasi bilinear, struktur biquad DF-II Transposed, stabilitas BIBO |<i>p</i><sub>i</sub>| &lt; 1).",
        "[9] <b>J. G. Proakis and D. G. Manolakis</b>, <i>Digital Signal Processing: Principles, Algorithms, and Applications</i>, 4th ed., Pearson, 2007. (Analisis pole-zero, faktorisasi SOS, sensitivitas kuantisasi koefisien IIR pada presisi terbatas).",
        "[10] <b>R. G. Lyons</b>, <i>Understanding Digital Signal Processing</i>, 3rd ed., Upper Saddle River, NJ, USA: Prentice Hall, 2011. (Penurunan DC Blocker orde-1 dan implementasi real-time pada prosesor tertanam).",
        "[11] <b>F. J. Harris</b>, 'On the Use of Windows for Harmonic Analysis with the Discrete Fourier Transform,' <i>Proceedings of the IEEE</i>, vol. 66, no. 1, pp. 51-83, Jan. 1978. (Jendela Hann, faktor daya koheren <i>U</i> = 0,375, sidelobe −31,5 dB).",
        "[12] <b>P. D. Welch</b>, 'The Use of Fast Fourier Transform for the Estimation of Power Spectra: A Method Based on Time Averaging Over Short, Modified Periodograms,' <i>IEEE Trans. Audio Electroacoust.</i>, vol. 15, no. 2, pp. 70-73, Jun. 1967.",
        "[13] <b>J. O. Smith III</b>, <i>Spectral Audio Signal Processing</i>, W3K Publishing, CCRMA, Stanford University, 2011. (Interpolasi puncak spektrum log-parabolik 3 titik).",
        "[14] <b>ISO 226:2023</b>, <i>Acoustics: Normal equal-loudness-level contours</i>, International Organization for Standardization, Geneva, Switzerland.",
    ]
    for r in refs:
        story.append(Paragraph(r, styles["Ref"]))

    doc.build(story, onFirstPage=on_page, onLaterPages=on_page)
    print(f"Generated Pure IEEE 1-column academic PDF: {OUT_PDF} ({OUT_PDF.stat().st_size:,} bytes)")
    package_overleaf_zip()


if __name__ == "__main__":
    build_pdf()
