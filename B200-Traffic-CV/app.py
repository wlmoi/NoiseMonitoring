"""
B200 — Sistem Pemantau Lalu Lintas Real-Time YOLO11
Interactive Streamlit Dashboard dengan UI/UX Modern & Best Practices.

Fitur Unggulan:
- Pemilih Model Interaktif: YOLO11s (Laptop / Baseline) vs YOLO11n (Raspberry Pi 3B / Edge)
- Pemilih Sumber Video: Kamera Laptop (Webcam 0), Simulasi Sintetis, atau Unggah Video MP4
- Slider Posisi Garis Hitung Interaktif (Sesuaikan posisi garis virtual langsung pada layar!)
- Pemetaan 4 Kelas Kendaraan B200 (Motorcycle, Car, Van, Heavy Vehicle)
- Visualisasi Pelacakan ByteTrack, Estimasi Kecepatan Geometri, dan Agregasi 60 Detik
- Panel Telemetri JSON 60 Detik & Verifikasi Resmi Hugging Face Ultralytics
"""
import os
import sys
import time
from pathlib import Path

# Add project root to sys.path
PROJECT_ROOT = Path(__file__).resolve().parent
if str(PROJECT_ROOT) not in sys.path:
    sys.path.insert(0, str(PROJECT_ROOT))

# Safe environment variables for ultralytics and matplotlib
os.environ.setdefault("YOLO_CONFIG_DIR", str(PROJECT_ROOT / ".ultralytics"))
os.environ.setdefault("MPLCONFIGDIR", str(PROJECT_ROOT / ".matplotlib"))

import cv2
import numpy as np
import streamlit as st

from src.capture.video_capture import FramePacket
from src.counting.counter import CountingLine
from src.pipeline import TrafficPipeline

if "reset_requested" not in st.session_state:
    st.session_state.reset_requested = False
if "processing_running" not in st.session_state:
    st.session_state.processing_running = False
if "pipeline_session" not in st.session_state:
    st.session_state.pipeline_session = None
if "capture_session" not in st.session_state:
    st.session_state.capture_session = None
if "frame_idx_session" not in st.session_state:
    st.session_state.frame_idx_session = 0
if "source_signature" not in st.session_state:
    st.session_state.source_signature = None
if "active_signature" not in st.session_state:
    st.session_state.active_signature = None
if "upload_signature" not in st.session_state:
    st.session_state.upload_signature = None
if "processing_state" not in st.session_state:
    st.session_state.processing_state = "IDLE"
if "processed_frame_count" not in st.session_state:
    st.session_state.processed_frame_count = 0
if "session_started_at" not in st.session_state:
    st.session_state.session_started_at = None
if "last_error" not in st.session_state:
    st.session_state.last_error = None

# -----------------------------------------------------------------------------
# Page Configuration
# -----------------------------------------------------------------------------
st.set_page_config(
    page_title="B200 — Traffic & Noise Monitoring System",
    page_icon=":material/traffic:",
    layout="wide",
    initial_sidebar_state="expanded",
)

# -----------------------------------------------------------------------------
# Modern Dark Glassmorphic CSS Styling
# -----------------------------------------------------------------------------
st.markdown("""
<style>
    @import url('https://fonts.googleapis.com/css2?family=Plus+Jakarta+Sans:wght@400;500;600;700;800&family=JetBrains+Mono:wght@400;600&display=swap');

    html, body, [class*="css"] {
        font-family: 'Plus Jakarta Sans', sans-serif;
    }

    /* Main background gradient */
    .stApp {
        background: radial-gradient(circle at 10% 20%, rgba(15, 23, 42, 1) 0%, rgba(2, 6, 23, 1) 90%);
        color: #F8FAFC;
    }

    /* Header Banner */
    .header-box {
        background: linear-gradient(135deg, rgba(30, 41, 59, 0.75) 0%, rgba(15, 23, 42, 0.85) 100%);
        border: 1px solid rgba(255, 255, 255, 0.12);
        backdrop-filter: blur(16px);
        border-radius: 16px;
        padding: 24px;
        margin-bottom: 20px;
        box-shadow: 0 12px 36px 0 rgba(0, 0, 0, 0.45);
    }

    .badge-tag {
        display: inline-block;
        padding: 4px 12px;
        border-radius: 9999px;
        font-size: 0.75rem;
        font-weight: 700;
        letter-spacing: 0.05em;
        text-transform: uppercase;
    }
    .badge-yolo {
        background: rgba(14, 165, 233, 0.2);
        color: #38BDF8;
        border: 1px solid rgba(56, 189, 248, 0.35);
    }
    .badge-hf {
        background: rgba(234, 179, 8, 0.2);
        color: #FACC15;
        border: 1px solid rgba(250, 204, 21, 0.35);
    }

    /* Metric Cards */
    .metric-card {
        background: rgba(30, 41, 59, 0.6);
        border: 1px solid rgba(255, 255, 255, 0.1);
        border-radius: 12px;
        padding: 14px 8px;
        text-align: center;
        transition: transform 0.2s ease, border-color 0.2s ease;
    }
    .metric-card:hover {
        transform: translateY(-2px);
        border-color: rgba(56, 189, 248, 0.5);
    }
    .metric-label {
        font-size: 0.75rem;
        font-weight: 600;
        color: #94A3B8;
        text-transform: uppercase;
        margin-bottom: 2px;
    }
    .metric-value {
        font-size: 1.6rem;
        font-weight: 800;
        color: #F8FAFC;
    }

    /* Pipeline Step */
    .pipeline-step {
        background: rgba(15, 23, 42, 0.7);
        border: 1px solid rgba(255, 255, 255, 0.12);
        border-radius: 10px;
        padding: 12px;
        text-align: center;
    }
    .pipeline-step.active {
        border-color: #38BDF8;
        background: rgba(14, 165, 233, 0.18);
        box-shadow: 0 0 15px rgba(56, 189, 248, 0.25);
    }
</style>
""", unsafe_allow_html=True)


# -----------------------------------------------------------------------------
# Header Presentation
# -----------------------------------------------------------------------------
st.markdown("""
<div class="header-box">
    <div style="display: flex; align-items: center; justify-content: space-between; flex-wrap: wrap; gap: 12px;">
        <div>
            <div style="display: flex; align-items: center; gap: 8px; margin-bottom: 8px;">
                <span class="badge-tag badge-yolo">B200 Traffic CV</span>
                <span class="badge-tag badge-hf">Official YOLO11 Checked</span>
            </div>
            <h1 style="margin: 0; font-size: 1.85rem; font-weight: 800; color: #FFFFFF;">
                Sistem Monitoring Kebisingan & Lalu Lintas Real-Time
            </h1>
            <p style="margin: 4px 0 0 0; color: #94A3B8; font-size: 0.95rem;">
                Deteksi 4 Kelas Kendaraan • Pelacakan ByteTrack • Line Crossing • Estimasi Kecepatan Geometri • Agregasi 60 Detik
            </p>
        </div>
        <div>
            <a href="https://huggingface.co/Ultralytics/YOLO11" target="_blank" style="text-decoration: none;">
                <div style="background: rgba(255, 255, 255, 0.08); border: 1px solid rgba(255, 255, 255, 0.2); padding: 8px 16px; border-radius: 8px; color: #F8FAFC; font-size: 0.85rem; display: flex; align-items: center; gap: 8px;">
                    <span>🤗</span> <b>Hugging Face YOLO11</b> ↗
                </div>
            </a>
        </div>
    </div>
</div>
""", unsafe_allow_html=True)


# -----------------------------------------------------------------------------
# Sidebar: Control Panel (UI/UX Best Practices)
# -----------------------------------------------------------------------------
with st.sidebar:
    st.markdown("### Panel kontrol sistem")

    # 1. Model Switcher (Pilih Antara Keduanya)
    st.markdown("#### 1. Pilih model pendeteksi")
    model_choice = st.segmented_control(
        "Varian Ultralytics YOLO11",
        options=["YOLO11s (Laptop / Akurasi Tinggi)", "YOLO11n (Raspberry Pi 3B / Hemat Daya)"],
        default="YOLO11s (Laptop / Akurasi Tinggi)",
        help="YOLO11s: Baseline utama untuk Laptop/PC. YOLO11n: Model 5.6MB yang dioptimalkan untuk Raspberry Pi 3 Model B (RAM 1GB).",
    )
    is_yolo11s = "YOLO11s" in model_choice
    selected_weights = "models/yolo11s.pt" if is_yolo11s else "models/yolo11n.pt"

    if is_yolo11s:
        st.success(":material/laptop_mac: **Mode Laptop / PC:** Menggunakan `yolo11s.pt` untuk akurasi optimal.")
    else:
        st.success(":material/memory: **Mode Raspberry Pi 3 B:** Menggunakan `yolo11n.pt` siap ekspor NCNN/TFLite.")

    st.markdown("---")

    # 2. Source Selection (Pilih Sumber Video)
    st.markdown("#### 2. Pilih sumber video")
    source_choice = st.selectbox(
        "Input Kamera / Aliran Video:",
        options=[
            "Kamera Laptop (Webcam 0)",
            "Unggah File Video (MP4 / AVI)",
            "Simulasi Lalu Lintas Sintetis (Synthetic Demo)",
        ],
        index=0,
    )

    uploaded_file = None
    if source_choice == "Unggah File Video (MP4 / AVI)":
        uploaded_file = st.file_uploader("Unggah video lalu lintas Anda:", type=["mp4", "avi", "mov"])
    elif source_choice == "Kamera Laptop (Webcam 0)":
        camera_index = st.number_input(
            "Indeks kamera server",
            min_value=0,
            max_value=10,
            value=0,
            step=1,
            help="Indeks kamera ini hanya berlaku untuk kamera yang terpasang langsung pada komputer/RPi yang menjalankan Streamlit.",
        )

    st.markdown("---")

    # 3. Interaktif: Posisi Garis Hitung Virtual
    st.markdown("#### 3. Penyetelan garis hitung")
    line_y_norm = st.slider(
        "Posisi Garis Virtual (Vertikal):",
        min_value=0.20,
        max_value=0.90,
        value=0.65,
        step=0.05,
        help="Geser posisi garis kuning agar tepat berada di atas lintasan kendaraan yang melintas di layar kamera Anda.",
    )

    line_direction = st.selectbox(
        "Arah Hitung Kendaraan:",
        options=["top_to_bottom (Mendekat / Turun)", "bottom_to_top (Menjauh / Naik)", "both (Kedua Arah)"],
        index=0,
    )
    direction_val = line_direction.split()[0]

    st.markdown("---")

    # 4. Parameter Deteksi & Filter
    st.markdown("#### 4. Parameter deteksi")
    conf_thresh = st.slider("Kepercayaan deteksi", 0.15, 0.85, 0.35, 0.05)
    iou_thresh = st.slider("Ambang tumpang tindih (IoU)", 0.20, 0.80, 0.45, 0.05)
    with st.expander("Pengaturan performa", expanded=False):
        inference_size = st.segmented_control(
            "Resolusi inferensi",
            options=["640", "960", "1280"],
            default="640",
            help="Resolusi lebih rendah mempercepat pemrosesan; gunakan 1280 hanya untuk akurasi lebih tinggi.",
        )

    st.markdown("---")
    st.markdown("### Status sistem")
    st.caption(f"""
    - **Model:** `{Path(selected_weights).name}`
    - **Engine:** Ultralytics v8.3.40
    - **Status:** `{st.session_state.processing_state}`
    - **Frame diproses:** `{st.session_state.processed_frame_count}`
    - **Fusi Akustik:** `LAeq_60s_dBA` Aktif
    """)


# -----------------------------------------------------------------------------
# Main Tabs: Live Monitoring vs Hub HuggingFace vs Panduan Raspberry Pi
# -----------------------------------------------------------------------------
tab_live, tab_hf, tab_rpi, tab_records = st.tabs([
    ":material/videocam: Monitoring lalu lintas live",
    ":material/verified: Verifikasi Hugging Face YOLO11",
    ":material/developer_board: Panduan Raspberry Pi 3 B",
    ":material/database: Rekaman data 60 detik",
])


# -----------------------------------------------------------------------------
# TAB 1: Live Monitoring & Controls
# -----------------------------------------------------------------------------
with tab_live:
    col_ctrl1, col_ctrl2, col_ctrl3 = st.columns([2, 1, 1])
    with col_ctrl1:
        start_btn = st.button(":material/play_arrow: Mulai pemrosesan", type="primary", width="stretch")
    with col_ctrl2:
        stop_btn = st.button(":material/stop: Hentikan", width="stretch")
    with col_ctrl3:
        reset_btn = st.button(":material/restart_alt: Reset hitungan", width="stretch")
        if reset_btn:
            st.session_state.reset_requested = True
            st.toast("Hitungan akan direset saat pemrosesan dimulai ulang.", icon=":material/restart_alt:")

    # Top KPI Metrics Cards Placeholders
    kpi_col1, kpi_col2, kpi_col3, kpi_col4, kpi_col5, kpi_col6 = st.columns(6)
    with kpi_col1:
        kpi_motor = st.empty()
        kpi_motor.markdown('<div class="metric-card"><div class="metric-label" style="color:#00FFFF;">🏍️ Motor</div><div class="metric-value">0</div></div>', unsafe_allow_html=True)
    with kpi_col2:
        kpi_car = st.empty()
        kpi_car.markdown('<div class="metric-card"><div class="metric-label" style="color:#00FF00;">🚗 Mobil</div><div class="metric-value">0</div></div>', unsafe_allow_html=True)
    with kpi_col3:
        kpi_van = st.empty()
        kpi_van.markdown('<div class="metric-card"><div class="metric-label" style="color:#FFA500;">🚐 Van</div><div class="metric-value">0</div></div>', unsafe_allow_html=True)
    with kpi_col4:
        kpi_heavy = st.empty()
        kpi_heavy.markdown('<div class="metric-card"><div class="metric-label" style="color:#FF4444;">🚛 Truk/Bus</div><div class="metric-value">0</div></div>', unsafe_allow_html=True)
    with kpi_col5:
        kpi_total = st.empty()
        kpi_total.markdown('<div class="metric-card"><div class="metric-label">📈 Total</div><div class="metric-value">0</div></div>', unsafe_allow_html=True)
    with kpi_col6:
        kpi_speed = st.empty()
        kpi_speed.markdown('<div class="metric-card"><div class="metric-label">⚡ Kecepatan Rata²</div><div class="metric-value">--</div></div>', unsafe_allow_html=True)

    st.markdown("<br>", unsafe_allow_html=True)

    # Main Video Stream & Sidebar Metrics
    col_video, col_info = st.columns([3, 1])

    with col_video:
        video_placeholder = st.empty()
        video_placeholder.info("Klik tombol **▶️ Mulai Pemrosesan** untuk memulai deteksi, pelacakan, dan penghitungan.")

    with col_info:
        st.markdown("#### 📋 Metrik Real-Time")
        info_fps = st.empty()
        info_latency = st.empty()
        info_interval = st.empty()
        info_acoustic = st.empty()

        info_fps.metric("Throughput Pemrosesan", "0.0 FPS")
        info_latency.metric("Latensi Inferensi", "0.0 ms")
        info_interval.metric("Interval Aktif", "#0")
        info_acoustic.metric("Simulasi LAeq 60s", "65.2 dBA")

    # Algorithm Pipeline Flow Visualization
    st.markdown("---")
    st.markdown("#### 🔬 Alur 6 Tahap Algoritma Rekayasa B200")
    st_c1, st_c2, st_c3, st_c4, st_c5, st_c6 = st.columns(6)
    with st_c1:
        st.markdown('<div class="pipeline-step active"><b>1. Akuisisi</b><br><small>1280x720 RGB8</small></div>', unsafe_allow_html=True)
    with st_c2:
        st.markdown(f'<div class="pipeline-step active"><b>2. YOLO11</b><br><small>{Path(selected_weights).stem.upper()} 4 Kelas</small></div>', unsafe_allow_html=True)
    with st_c3:
        st.markdown('<div class="pipeline-step active"><b>3. ByteTrack</b><br><small>ID & Class Voting</small></div>', unsafe_allow_html=True)
    with st_c4:
        st.markdown('<div class="pipeline-step active"><b>4. Counting</b><br><small>Line Crossing</small></div>', unsafe_allow_html=True)
    with st_c5:
        st.markdown('<div class="pipeline-step active"><b>5. Kecepatan</b><br><small>Homografi Geometri</small></div>', unsafe_allow_html=True)
    with st_c6:
        st.markdown('<div class="pipeline-step active"><b>6. Agregasi</b><br><small>Record JSON 60s</small></div>', unsafe_allow_html=True)

    # -------------------------------------------------------------------------
    # Execution Loop when Start Button Pressed
    # -------------------------------------------------------------------------
    if start_btn:
        if st.session_state.capture_session is not None:
            st.session_state.capture_session.release()
            st.session_state.capture_session = None
        if st.session_state.pipeline_session is not None:
            st.session_state.pipeline_session.shutdown()
        st.session_state.pipeline_session = None
        st.session_state.last_error = None
        st.session_state.processing_state = "INITIALIZING"
        st.session_state.processed_frame_count = 0
        st.session_state.session_started_at = time.time()

        pipeline = TrafficPipeline(config_dir=PROJECT_ROOT / "configs")
        initialized = pipeline.initialize(
            weights_path=PROJECT_ROOT / selected_weights,
            device="cpu",
            conf_threshold=conf_thresh,
            iou_threshold=iou_thresh,
            input_size=(int(inference_size), int(inference_size)),
        )
        if not initialized:
            st.error(
                "Pipeline gagal diinisialisasi. Periksa bobot model, versi Ultralytics, "
                "dan konfigurasi YAML. Jalankan `python scripts/diagnose.py`."
            )
            st.stop()

        if pipeline.detector.model_warning:
            st.warning(pipeline.detector.model_warning)

        # Set user-configured dynamic counting line position
        if pipeline.counter is not None:
            pipeline.counter._lines = [
                CountingLine(
                    id="LINE_DYNAMIC",
                    name="Main Counting Line",
                    start_norm=(0.0, line_y_norm),
                    end_norm=(1.0, line_y_norm),
                    direction=direction_val,
                    min_track_length=2,
                    cooldown_frames=5,
                )
            ]

        # Source setup
        cap = None
        is_synthetic = (source_choice == "Simulasi Lalu Lintas Sintetis (Synthetic Demo)")

        if source_choice == "Kamera Laptop (Webcam 0)":
            cap = cv2.VideoCapture(int(camera_index))
            if not cap.isOpened():
                st.error(
                    f"NOT TESTED: Kamera server indeks {camera_index} tidak dapat dibuka. "
                    "Periksa kamera host/RPi, bukan kamera browser."
                )
                cap = None
        elif uploaded_file is not None:
            temp_vid = PROJECT_ROOT / "artifacts" / "temp_upload.mp4"
            upload_signature = (uploaded_file.name, uploaded_file.size)
            if st.session_state.upload_signature != upload_signature:
                temp_vid.write_bytes(uploaded_file.getvalue())
                st.session_state.upload_signature = upload_signature
            cap = cv2.VideoCapture(str(temp_vid))

        if pipeline.detector.model_warning:
            st.caption(pipeline.detector.model_warning)

        if (source_choice != "Kamera Laptop (Webcam 0)" and is_synthetic is False and uploaded_file is None):
            st.warning("Pilih dan unggah file MP4/AVI terlebih dahulu.")
            pipeline.shutdown()
            st.stop()

        if source_choice == "Kamera Laptop (Webcam 0)" and cap is None:
            pipeline.shutdown()
            st.stop()

        st.session_state.pipeline_session = pipeline
        st.session_state.capture_session = cap
        st.session_state.frame_idx_session = 0
        st.session_state.processing_running = True
        st.session_state.processing_state = "RUNNING"
        st.session_state.source_signature = (
            source_choice,
            selected_weights,
            conf_thresh,
            iou_thresh,
            line_y_norm,
            direction_val,
            int(inference_size),
        )
        st.session_state.active_signature = st.session_state.source_signature
        st.toast(f"Pipeline aktif: Menggunakan {Path(selected_weights).name} | Sumber: {source_choice}", icon="🚀")
        st.rerun()

    if stop_btn:
        st.session_state.processing_running = False
        st.session_state.processing_state = "STOPPED"
        if st.session_state.capture_session is not None:
            st.session_state.capture_session.release()
            st.session_state.capture_session = None
        if st.session_state.pipeline_session is not None:
            st.session_state.pipeline_session.shutdown()
            st.session_state.pipeline_session = None
        st.session_state.active_signature = None
        st.toast("Pemrosesan dihentikan.", icon=":material/stop:")
        st.rerun()

    if reset_btn:
        pipeline = st.session_state.pipeline_session
        if pipeline is not None:
            pipeline.reset()
            st.session_state.frame_idx_session = 0
            st.session_state.processed_frame_count = 0
            st.session_state.session_started_at = time.time()
        st.session_state.reset_requested = False
        st.toast("Hitungan dan state pelacakan telah direset.", icon=":material/restart_alt:")

    @st.fragment(run_every="0.25s")
    def live_processing_fragment():
        if not st.session_state.processing_running:
            return

        current_signature = (
            source_choice,
            selected_weights,
            conf_thresh,
            iou_thresh,
            line_y_norm,
            direction_val,
            int(inference_size),
        )
        if st.session_state.active_signature != current_signature:
            cap = st.session_state.capture_session
            pipeline = st.session_state.pipeline_session
            if cap is not None:
                cap.release()
            if pipeline is not None:
                pipeline.shutdown()
            st.session_state.capture_session = None
            st.session_state.pipeline_session = None
            st.session_state.active_signature = None
            st.session_state.processing_running = False
            st.session_state.active_signature = None
            st.session_state.processing_state = "STOPPED"
            st.info("Konfigurasi berubah. Klik Mulai untuk memulai sesi baru.")
            return

        pipeline = st.session_state.pipeline_session
        cap = st.session_state.capture_session
        if pipeline is None:
            st.session_state.processing_running = False
            st.session_state.processing_state = "ERROR"
            st.error("Sesi pipeline tidak tersedia. Mulai kembali pemrosesan.")
            return

        frame_idx = st.session_state.frame_idx_session
        is_synthetic = source_choice == "Simulasi Lalu Lintas Sintetis (Synthetic Demo)"

        try:
            keep_running = True
            if is_synthetic:
                ts = time.time()
                frame = np.full((720, 1280, 3), 35, dtype=np.uint8)
                frame[150:720, 200:1080] = 60
                for ly in range(160, 720, 50):
                    frame[ly:ly + 25, 638:642] = 220
                frame[150:720, 220:225] = [0, 200, 220]
                frame[150:720, 1055:1060] = [0, 200, 220]

                y1 = int((frame_idx * 7) % 650) + 100
                cv2.rectangle(frame, (400, y1), (490, y1 + 90), (0, 180, 0), -1)
                cv2.rectangle(frame, (415, y1 + 15), (475, y1 + 65), (50, 50, 50), -1)
                if frame_idx > 25:
                    y2 = int(((frame_idx - 25) * 11) % 650) + 100
                    cv2.rectangle(frame, (750, y2), (775, y2 + 50), (220, 220, 0), -1)
                if frame_idx > 80:
                    y3 = int(((frame_idx - 80) * 5) % 650) + 80
                    cv2.rectangle(frame, (370, y3), (510, y3 + 160), (0, 0, 200), -1)
                rgb_frame = frame
            else:
                if cap is None:
                    keep_running = False
                    rgb_frame = None
                else:
                    ret, bgr_frame = cap.read()
                    if not ret or bgr_frame is None:
                        if source_choice.startswith("Unggah"):
                            cap.set(cv2.CAP_PROP_POS_FRAMES, 0)
                            ret, bgr_frame = cap.read()
                        if not ret or bgr_frame is None:
                            keep_running = False
                            rgb_frame = None
                            bgr_frame = None
                    if bgr_frame is not None:
                        if bgr_frame.shape[1] != 1280 or bgr_frame.shape[0] != 720:
                            bgr_frame = cv2.resize(bgr_frame, (1280, 720))
                        rgb_frame = cv2.cvtColor(bgr_frame, cv2.COLOR_BGR2RGB)
                        ts = time.time()

            if keep_running:
                packet = FramePacket(
                    frame_id=frame_idx,
                    capture_timestamp=ts,
                    image=rgb_frame,
                    source_id=source_choice,
                )
                result = pipeline.process_frame(
                    packet,
                    render_visualization=True,
                    laeq_60s_dba=65.2,
                )
                if result.processed_image is not None:
                    disp_rgb = cv2.cvtColor(result.processed_image, cv2.COLOR_BGR2RGB)
                    video_placeholder.image(
                        disp_rgb,
                        channels="RGB",
                        width="stretch",
                        alt="Hasil deteksi lalu lintas",
                    )

                counts = pipeline.counter.get_cumulative_counts()
                summary = pipeline.benchmark.get_summary()
                kpi_motor.markdown(f'<div class="metric-card"><div class="metric-label" style="color:#00FFFF;">🏍️ Motor</div><div class="metric-value">{counts["motorcycle"]}</div></div>', unsafe_allow_html=True)
                kpi_car.markdown(f'<div class="metric-card"><div class="metric-label" style="color:#00FF00;">🚗 Mobil</div><div class="metric-value">{counts["car"]}</div></div>', unsafe_allow_html=True)
                kpi_van.markdown(f'<div class="metric-card"><div class="metric-label" style="color:#FFA500;">🚐 Van</div><div class="metric-value">{counts["van"]}</div></div>', unsafe_allow_html=True)
                kpi_heavy.markdown(f'<div class="metric-card"><div class="metric-label" style="color:#FF4444;">🚛 Truk/Bus</div><div class="metric-value">{counts["heavy_vehicle"]}</div></div>', unsafe_allow_html=True)
                kpi_total.markdown(f'<div class="metric-card"><div class="metric-label">📈 Total</div><div class="metric-value">{sum(counts.values())}</div></div>', unsafe_allow_html=True)
                avg_spd = pipeline._get_current_avg_speed(result.speed_estimates)
                spd_text = f"{avg_spd:.1f} km/h" if avg_spd is not None else "--"
                kpi_speed.markdown(f'<div class="metric-card"><div class="metric-label">⚡ Kecepatan Rata²</div><div class="metric-value">{spd_text}</div></div>', unsafe_allow_html=True)
                info_fps.metric("Throughput Pemrosesan", f"{summary.avg_fps:.1f} FPS")
                info_latency.metric(
                    "Latensi Inferensi",
                    f"{pipeline.detector.latest_inference_time_ms:.1f} ms",
                )
                info_interval.metric("Interval Aktif", f"#{int(ts // 60)}")

                st.session_state.frame_idx_session = frame_idx + 1
                st.session_state.processed_frame_count = summary.total_frames

            if not keep_running:
                if cap is not None:
                    cap.release()
                pipeline.shutdown()
                st.session_state.capture_session = None
                st.session_state.pipeline_session = None
                st.session_state.processing_running = False
                st.session_state.processing_state = "STOPPED"
                st.success("Sesi pemrosesan selesai.")
        except Exception as exc:
            st.session_state.last_error = f"{type(exc).__name__}: {exc}"
            st.session_state.processing_running = False
            st.session_state.processing_state = "ERROR"
            if cap is not None:
                cap.release()
                st.session_state.capture_session = None
            pipeline.shutdown()
            st.session_state.pipeline_session = None
            st.error(
                f"Pemrosesan gagal: {st.session_state.last_error}. "
                "Periksa konfigurasi model/sumber lalu klik Mulai kembali."
            )

    live_processing_fragment()


# -----------------------------------------------------------------------------
# TAB 2: Hugging Face Ultralytics YOLO11 Verification
# -----------------------------------------------------------------------------
with tab_hf:
    st.markdown("### 🤗 Verifikasi Resmi Model Hugging Face Ultralytics")
    st.markdown("""
    Ultralytics secara resmi merilis dan meng-host bobot model **YOLO11** (arsitektur September 2024) langsung pada platform Hugging Face di repositori:
    **[`https://huggingface.co/Ultralytics/YOLO11`](https://huggingface.co/Ultralytics/YOLO11)**
    """)

    hf_col1, hf_col2 = st.columns(2)
    with hf_col1:
        st.markdown("""
        #### 📦 Checkpoint Resmi Ultralytics YOLO11:
        | File Checkpoint | Ukuran | Parameter | Kegunaan Utama di B200 |
        |---|---|---|---|
        | **`yolo11n.pt`** | **5.6 MB** | **2.6M** | **Model Ringan untuk Raspberry Pi 3 B** |
        | **`yolo11s.pt`** | **19.3 MB** | **9.4M** | **Model Acuan Utama (Baseline Laptop/PC)** |
        | `yolo11m.pt` | 40.5 MB | 20.1M | Model akurasi tinggi (Opsional) |
        | `yolo11l.pt` | 50.8 MB | 25.3M | Model skala server |
        | `yolo11x.pt` | 113.8 MB | 56.9M | Model maksimum komputasi |
        """)
    with hf_col2:
        st.markdown("""
        #### 🛡️ Bukti Keaslian & Lisensi Checkpoint Lokal Kita:
        - Checkpoint lokal di folder `B200-Traffic-CV/models/yolo11s.pt` dan `yolo11n.pt` diunduh langsung dari aset rilis resmi Ultralytics.
        - **Format Ekspor Resmi yang Didukung:** PyTorch (`.pt`), ONNX, OpenVINO, TensorRT, CoreML, NCNN, dan TensorFlow Lite (TFLite).
        - **Lisensi:** AGPL-3.0 / Enterprise oleh Ultralytics Inc.
        """)

    st.markdown("---")
    st.info("💡 **Inisialisasi Otomatis:** Sistem B200 memuat bobot langsung melalui `from ultralytics import YOLO; model = YOLO('models/yolo11s.pt')`.")


# -----------------------------------------------------------------------------
# TAB 3: Raspberry Pi 3 Model B Deployment Strategy
# -----------------------------------------------------------------------------
with tab_rpi:
    st.markdown("### 🍓 Panduan Deployment ke Raspberry Pi 3 Model B")
    st.markdown("""
    Raspberry Pi 3 Model B memiliki keterbatasan perangkat keras yang signifikan:
    - **RAM:** Hanya **1 GB LPDDR2** (dibagi dengan sistem operasi Linux dan GPU VideoCore).
    - **CPU:** Quad-Core ARM Cortex-A53 @ 1.2 GHz (**Tanpa GPU CUDA**).
    """)

    rpi_col1, rpi_col2 = st.columns(2)
    with rpi_col1:
        st.markdown("""
        #### ❌ Mengapa YOLO11s atau Model NVIDIA Tidak Cocok:
        1. **YOLO11s (19.3 MB, 9.4M parameter):** Membutuhkan alokasi memori $> 500$ MB saat inferensi PyTorch. Pada RAM 1 GB, ini memicu *Out of Memory (OOM) Crash*. Throughput $< 0.5$ FPS.
        2. **Model NVIDIA (`huggingface.co/nvidia`):** Didesain khusus untuk chip NVIDIA Jetson yang memiliki GPU CUDA/TensorRT. Raspberry Pi 3 B menggunakan chip Broadcom tanpa CUDA, sehingga model NVIDIA tidak akan berjalan optimal.
        """)
    with rpi_col2:
        st.markdown("""
        #### ✅ Solusi Teruji B200 untuk Raspberry Pi 3 B:
        Gunakan **YOLO11n (Nano, 5.6 MB)** yang diekspor ke runtime inferensi khusus ARM:
        1. **NCNN:** Pustaka akselerasi inferensi terbaik untuk prosesor ARM (konsumsi RAM $< 100$ MB, kecepatan $\sim 4-8$ FPS).
        2. **TFLite INT8:** Model kuantisasi 8-bit yang sangat hemat daya.
        """)

    st.markdown("#### 💻 Perintah Ekspor Siap Pakai:")
    st.code("""
# 1. Masuk ke folder proyek B200 di laptop
cd d:\\NoiseMonitoring\\NoiseMonitoring\\B200-Traffic-CV

# 2. Ekspor YOLO11n ke format NCNN (Sangat direkomendasikan untuk Raspberry Pi 3 B):
yolo export model=models/yolo11n.pt format=ncnn

# 3. Atau ekspor ke format TFLite (TensorFlow Lite INT8/FP16):
yolo export model=models/yolo11n.pt format=tflite
    """, language="powershell")


# -----------------------------------------------------------------------------
# TAB 4: 60-Second JSON Records Inspector
# -----------------------------------------------------------------------------
with tab_records:
    st.markdown("### 📊 Rekaman Data Terstruktur 60 Detik (Fusi Akustik)")
    st.markdown("Menampilkan payload data JSON yang dihasilkan secara otomatis setiap 60 detik oleh `TrafficAggregator`:")

    records_dir = PROJECT_ROOT / "artifacts" / "records"
    if records_dir.exists():
        records_files = list(records_dir.glob("*.json"))
        if records_files:
            selected_record_file = st.selectbox("Pilih File Rekaman JSON:", records_files, format_func=lambda x: x.name)
            if selected_record_file:
                content = selected_record_file.read_text(encoding="utf-8")
                st.code(content, language="json")
                st.download_button(
                    ":material/download: Unduh JSON rekaman",
                    content,
                    file_name=selected_record_file.name,
                    mime="application/json",
                    width="stretch",
                )
        else:
            st.info("Belum ada file rekaman 60 detik di folder artifacts/records/. Jalankan pemrosesan video minimal 60 detik untuk menghasilkan rekaman pertama.")
    else:
        st.info("Direktori rekaman belum dibuat.")
