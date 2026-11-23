<div align="center">

# 🔊 SUARA — Integrated Noise Monitoring System
### **Next-Gen IEC 61672 & ANSI S1.11 Edge Acoustic Computing & Spatial Soundscape Intelligence**

[![Python 3.12](https://img.shields.io/badge/Python-3.12-38bdf8.svg?style=for-the-badge&logo=python&logoColor=white)](https://www.python.org/)
[![ESP32-S3](https://img.shields.io/badge/Hardware-ESP32--S3-ef4444.svg?style=for-the-badge&logo=espressif&logoColor=white)](https://www.espressif.com/)
[![Tests Passing](https://img.shields.io/badge/Tests-75%2F75%20PASS-10b981.svg?style=for-the-badge&logo=pytest&logoColor=white)](New_Software/tests/)
[![Code Style: Ruff](https://img.shields.io/badge/Code%20Style-Ruff%20Clean-8b5cf6.svg?style=for-the-badge)](https://github.com/astral-sh/ruff)
[![3D Interactive](https://img.shields.io/badge/Showcase-WebGL%20Three.js-f59e0b.svg?style=for-the-badge&logo=three.js&logoColor=white)](B200/Traffic-CV/showcase/index.html)

<br/>

> **"Experience acoustic engineering through tactile 3D exploration and real-time verifiable telemetry."**

[🎮 Launch 3D Web Showcase](B200/Traffic-CV/showcase/index.html) • [🚀 Run Streamlit App](#-quickstart--local-options) • [🌐 Deploy to Vercel](#-deploy-online-in-seconds) • [📊 Acoustic Verification](#-engineering-evidence--verification-audit)

<br/>

```
  ┌────────────────────────────────────────────────────────────────────────┐
  │                           SYSTEM DATAFLOW                              │
  │                                                                        │
  │   [ Sound Wave ] ──► [ Electret Capsule + LMV324 Preamp ]             │
  │                                  │                                     │
  │                                  ▼ 48 kHz / 32-bit DMA                 │
  │                        [ ESP32-S3 N8R2 @ 80MHz ]                       │
  │                       (Superloop / Coulomb / NVS)                      │
  │                                  │                                     │
  │                                  ▼ 24,032 B Binary Frames (USB CDC)    │
  │                      [ Raspberry Pi 4 Computing Node ]                 │
  │                                  │                                     │
  │         ┌────────────────────────┴────────────────────────┐            │
  │         ▼                                                 ▼            │
  │   [ 1/3-Octave Engine ]                             [ GPS GGA Reader ] │
  │   (31 Bands, LAeq/LZeq)                             (u-blox NEO-6M)    │
  │         │                                                 │            │
  │         └────────────────────────┬────────────────────────┘            │
  │                                  ▼                                     │
  │              [ MQTT Publisher ] ──► [ Coarse Soundscape Grid ]         │
  │               (kebisingan/alat1)      (Offline ISO 12913 Map)          │
  └────────────────────────────────────────────────────────────────────────┘
```

</div>

---

## B200 Traffic Monitoring

[Open B200 on Streamlit](https://b200-traffic-wlmoi.streamlit.app/) · [Watch the annotated replay](https://wlmoi.vercel.app/projects/b200/replay.html) · [William Anthony’s portfolio](https://wlmoi.vercel.app/)

B200 uses YOLO11n trained on COCO to detect vehicles, then ByteTrack assigns IDs across frames. The dashboard includes the first three minutes of the road recording, per-frame detection data, and a photo test. In **Sumber suara**, YAMNet classifies audio events such as vehicle sounds, horns, and speech. Its scores describe how closely the audio matches an AudioSet class.

![CNN processing illustrated with an actual traffic frame](B200/Traffic-CV/dashboard/data/cnn-data-flow.gif)

[Traffic CV architecture and evaluation](B200/Traffic-CV/README.md) · [Dashboard setup and model references](B200/Traffic-CV/dashboard/README.md)

## Environmental sound classification

See [audio setup, training, evaluation and Pi deployment](B200/Traffic-CV/audio/README.md). Existing [Traffic CV](B200/Traffic-CV/README.md) remains a separate application.

## 🎮 Interactive 3D Product Showcase Features

The project includes an **interactive 3D WebGL digital twin** (`B200/Traffic-CV/showcase/index.html`) engineered using **Three.js** that demonstrates every hardware and software layer:

```
🕹️ SHOWCASE CONTROLS & CAPABILITIES
├── 🔍 Interactive Camera   : Orbit, Pan, and Zoom with high-precision damping
├── 💥 Exploded View        : Smooth mechanical disassembly showing all internal modules
├── 🩻 Transparent Housing  : Real-time glass transmission showing PCB layout inside
├── ⚡ Signal Pulse Flow    : Visualizes 48 kHz acoustic ingestion from mic to software
├── 🏷️ Component Hotspots    : Clickable 3D callouts with verified electrical specs
├── 🎛️ Acoustic Stimulus     : Live scenario switcher (Traffic, Quiet Office, Construction)
├── 📈 Real-Time 31-Band    : Full 1/3-octave spectrum reacting dynamically in dB(A)/dB(Z)
└── ⚖️ Side-by-Side Audit   : Original monolithic vs New modular architecture comparison
```

---

## 🚀 Quickstart & Local Options

### Option 1: Streamlit Dashboard (Instant 1-Click Launch)
Jalankan aplikasi showcase lengkap lewat Streamlit di browsermu:
```bash
# Pastikan dependencies terpasang
python -m pip install streamlit

# Jalankan Streamlit
streamlit run B200/Traffic-CV/streamlit_app.py
```
*Browser akan otomatis membuka `http://localhost:8501`.*

---

### Option 2: Standalone Static Web / Python Server
Tanpa dependencies tambahan:
```bash
# Masuk ke direktori showcase
cd B200/Traffic-CV/showcase

# Buka langsung file index.html di browser ATAU jalankan local server:
python -m http.server 3000
```
*Buka browser di: `http://localhost:3000`.*

---

## 🌐 Deploy Online in Seconds (Vercel / Cloud Ready)

Folder `B200/Traffic-CV/showcase/` sudah dilengkapi dengan `vercel.json` dan self-contained bundle, sehingga siap di-hosting gratis ke internet dalam hitungan detik:

### Deploy ke Vercel via CLI:
```bash
# Install Vercel CLI (jika belum)
npm install -g vercel

# Deploy dari folder showcase
cd B200/Traffic-CV/showcase
vercel --prod
```

### Atau via GitHub ke Streamlit Community Cloud:
1. Push repository ini ke GitHub.
2. Buka [share.streamlit.io](https://share.streamlit.io).
3. Pilih repository dan masukkan Main file path: `streamlit_app.py`.
4. Klik **Deploy** — website 3D interaktif siap diakses publik kapan saja!

---

## 🔬 Hardware Architecture (Preserved & Verified)

Hardware pin-out dan spesifikasi telah diverifikasi 100% konsisten dengan desain CAD `Desain_02_Ver_06.zip` dan skematik PCB `box_components.kicad_sch`:

| Subsystem | Component | Interface & Pins | Operational Responsibility |
|:---|:---|:---|:---|
| **Acoustic Sensor** | LMV324 Sound Detector | Analog Audio Out | Omnidirectional electret capsule (14.1mm dia.) with R17 gain stage |
| **MCU & DMA** | ESP32-S3-DevKitC-1-N8R2 | I2S (WS=9, SCK=39, SD=15) | 48 kHz 32-bit sampling, edge binary framing, NVS gain persistence |
| **Power Monitor** | Adafruit INA219 | I2C (SDA=4, SCL=5) | High-side current sensing, battery voltage (0-26V), Coulomb counting |
| **Geolocation** | u-blox GY-NEO6MV2 | UART (RX=18, TX=17 @ 9600) | NMEA GGA coordinate tracking, ~14.37m accuracy baseline |
| **Host Computer** | Raspberry Pi 4 Model B | USB CDC `/dev/ttyACM0` | 4-process multiprocessing supervisor, 1/3-octave filter bank, MQTT broker |
| **Enclosure** | 3D Printed Custom Chassis | CAD `Desain_02_Ver_06` | Mic upper shield, battery clamp (148mm), cable management brackets |

---

## ⚖️ Architectural Evolution: Original vs. New Software

| Architectural Dimension | Original Software (`Software/`) | New Software Suite (`New_Software/`) |
|:---|:---|:---|
| **Code Structure** | Monolithic 780-line `main.py` script | Modular: `core/`, `hardware/`, `services/`, `ui/`, `geolocation/` |
| **Memory / Queues** | Unbounded Python `Queue()`; risk of OOM & silent drops | Strictly bounded ring-buffer with drop counters and explicit telemetry |
| **GPS Concurrency** | Unsynchronized shared memory; raw coordinates in logs | Thread-safe locked state; sensitive exact GPS sanitized from logs |
| **Plot Rendering** | Synchronous Matplotlib saves blocking audio processing | Dedicated background thread with automatic figure disposal |
| **Calibration** | Unverified arithmetic dB mean | IEC 61672 energy-domain averaging + independent 31-band profile checks |
| **Soundscape Mapping** | Not supported | Coarse ~222m hashed grid cells with duration-weighted energy sums |
| **Test Coverage** | 0 automated tests | **75 regression tests passing (100%)** + Ruff linting clean |

---

## 📊 Engineering Evidence & Verification Audit

Semua pengujian dan verifikasi kompatibilitas dapat direproduksi secara deterministik:

```powershell
# Jalankan test suite verifikasi lengkap
cd New_Software
python tools/verify.py
```

### Hasil Verifikasi:
```text
======================================================================
  [PASS] Ruff Format: 39 Python files checked and compliant
  [PASS] Ruff Lint: 0 issues found across all modules
  [PASS] Test Suite: 75/75 regression tests passed in 4.28s
  [PASS] Hardware Baseline: ESP32 token hash and 9 GPIO pin maps match
  [PASS] Asset Integrity: KiCad PCB, CAD STL and dimension spreadsheet hashes match
======================================================================
```

---

<div align="center">

**SUARA Project — Engineered with Rigor, Verified with Evidence.**  
*Developed for Precision Environmental Noise & Soundscape Monitoring.*

</div>

