# SUARA Standalone ESP32-S3 System Architecture

> **Metrological Status**: **IEC 61672 Class 1 Design Target** (Digital Processing Architecture — NOT IEC Class 1 Certified). See [ACOUSTIC_DESIGN_REVIEW.md](ACOUSTIC_DESIGN_REVIEW.md) and [ACOUSTIC_CONSULTANT_AUDIT.md](ACOUSTIC_CONSULTANT_AUDIT.md).

## 1. Architectural Shift: Raspberry Pi + ESP32 Bridge → Standalone ESP32-S3 Instrument
The legacy SUARA system (`New_Software.zip`) split execution across two processors: an Arduino ESP32-S3 (`edge.cpp`) running at 80 MHz streaming 24,032-byte USB CDC binary frames to a Raspberry Pi 4 running 4 Python multiprocessing workers (`main.py`).

The new **SUARA Standalone ESP32-S3 Architecture** eliminates the Raspberry Pi completely, consolidating deterministic real-time metrology, 31-band fractional-octave analysis, 4096-point calibrated FFT, peak-preserving waveform streaming, on-device automatic calibration & SOS EQ optimization, GUM uncertainty estimation, lossless PCM24 WAV recording, native compact acoustic & OV5640 traffic intelligence, MQTT v1/v2 telemetry, and a zero-CDN embedded web instrumentation server onto a single **ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100)** module (dual-core Xtensa LX7 @ 240 MHz, 512 KiB internal SRAM, 8 MiB Octal PSRAM, 16 MiB Flash).

## 2. End-to-End Real-Time Dataflow

```text
                       ┌─────────────────────────────────────────────────────────────┐
                       │                 CORE 1 (DEDICATED METROLOGY)                │
                       │  Priority: Highest | Zero Heap Alloc | 10.667 ms Deadline   │
  ┌──────────┐  I2S0   │  ┌──────────────┐   ┌────────────────┐   ┌───────────────┐  │
  │ INMP441  ├────────►│  │ audio_driver │──►│audio_integrity │──►│acoustic_engine│  │
  │ 48kHz    │ DMA SRAM│  │ (24-bit PCM) │   │(drop/clip/zero)│   │(512-samp blk) │  │
  │ 24-bit   │         │  └──────────────┘   └────────────────┘   └───────┬───────┘  │
  └──────────┘         │                                                  │          │
                       │  ┌───────────────────┬───────────────────┬───────┴───────┐  │
                       │  ▼                   ▼                   ▼               ▼  │
                       │  A/C/Z Weighting   31-Band Multirate  4096-pt Hann    Waveform
                       │  + F/S + LCpeak    1/3-Octave Bank    FFT & PSD      Min/Max Env
                       │  + Double Leq      (63Hz-8kHz valid)  + Descriptors     │
                       │  + Stats/Events/Tonal/Exposure/Uncertainty              │
                       └──────────────────────────┬──────────────────────────────┘
                                                  │ Single Source of Truth:
                                                  │ MeasurementRecord + AcousticFeatures
                       ┌──────────────────────────▼──────────────────────────────┐
                       │          CORE 0 (SERVICES, UI, STORAGE, EDGE AI)        │
                       │  ┌──────────────┐ ┌──────────────┐ ┌──────────────────┐ │
                       │  │ web_server   │ │ mqtt_service │ │ data_logger &    │ │
                       │  │ REST + WS    │ │ legacy + v2  │ │ PCM24 WAV rec    │ │
                       │  │ (gzipped UI) │ │ (offline Q)  │ │ (LittleFS / SD)  │ │
                       │  └──────────────┘ └──────────────┘ └──────────────────┘ │
                       │  ┌──────────────┐ ┌──────────────┐ ┌──────────────────┐ │
                       │  │audio_classif.│ │OV5640 vision │ │ system_health    │ │
                       │  │(native C++   │ │+ tracker +   │ │ Resource Governor│ │
                       │  │ <32KiB Flash)│ │sensor_fusion │ │ + POST + CLI     │ │
                       │  └──────────────┘ └──────────────┘ └──────────────────┘ │
                       └─────────────────────────────────────────────────────────┘
```

## 3. Core Isolation & Memory Partitioning Policy

| Resource | Allocation Policy | Rationale |
| :--- | :--- | :--- |
| **Core 1** | `audio_dma_task` (prio 22), `acoustic_dsp_task` (prio 20) | Strict isolation from Wi-Fi/TCP/IP (Core 0), HTTP/WebSocket, camera capture, and SD I/O. Every 512-sample block must finish well within its $512 / 48000 = 10.6667\text{ ms}$ real-time budget. |
| **Core 0** | Wi-Fi/LWIP, `web_server`, `mqtt_service`, `terminal`, `data_logger`, `recorder_io`, `audio_classifier`, `vision_task`, `system_health` | Non-metrology tasks; may be throttled or shed by the Resource Governor without affecting acoustic accuracy. |
| **Internal DMA SRAM** | I2S DMA descriptors & ping-pong buffers (`MALLOC_CAP_INTERNAL \| MALLOC_CAP_DMA`), DSP filter states, accumulators, critical stacks | Deterministic single-cycle access; avoids Octal PSRAM cache misses during real-time 48 kHz DSP. |
| **8 MiB Octal PSRAM** | Single OV5640 QVGA framebuffer, bounded WAV pre-trigger/recording ring, HTTP/WS scratch buffers, FFT/waterfall history, vision background model | High-capacity storage for non-hard-real-time visual and buffered assets. |
| **16 MiB Flash (`partitions.csv`)** | `nvs` (Wi-Fi/app config), `cal_nvs` (dedicated CRC32 calibration profiles), `otadata`, dual `app` slots (or large factory app), `storage` (LittleFS journal & web fallback) | Separates immutable firmware, low-write calibration NVS, and wear-leveled measurement logs. |

## 4. Single-Source-of-Truth `MeasurementRecord`
A central architectural mandate is that **one single authoritative `MeasurementRecord` struct** produced by `acoustic_engine` feeds:
1. The embedded Web UI (`/api/metrics`, `/ws/telemetry`) — JavaScript performs **zero** acoustic SPL/Leq/FFT math.
2. Legacy MQTT (`kebisingan/alat1`, exact 41-field schema) and MQTT v2 (`suara/{device_id}/*`).
3. Append-only CRC32 measurement journal (`data_logger`) and CSV/JSON exports.
4. Multimodal fusion (`sensor_fusion`) and engineering terminal queries (`slm status`, `octave status`).

This eliminates discrepancies between logged, displayed, and transmitted sound levels.

## 5. Unified Single-Firmware Dynamic Operating Modes
Operators switch modes dynamically via Web UI, REST API, or Terminal CLI **without reflashing**:
1. `FULL_MULTIMODAL` (default): Precision SLM + 31-band + FFT + Waveform + Acoustic Classifier + OV5640 Traffic Vision + Fusion + Web UI + MQTT.
2. `PRECISION_SLM`: Metrology-only mode; pauses camera and ML inference for maximum thermal/electrical quietness and CPU headroom.
3. `ACOUSTIC_INTELLIGENCE`: SLM + 31-band + FFT + Acoustic Classifier + Event Detector (camera disabled).
4. `TRAFFIC_VISION`: SLM + OV5640 Traffic Vision + Object Tracker + Temporal Fusion.
5. `CALIBRATION`: Interactive Mode B / Mode C calibration workflow (suspends normal survey logging & legacy alerts while active; sets `calib_mode=1`).
6. `RECORDING`: Prioritizes lossless PCM24 48 kHz WAV capture alongside continuous metrology.
7. `DIAGNOSTICS`: Runs `DIGITAL_SELF_TEST`, I2S signal health inspection, pin/health diagnostics (isolated from live telemetry).
8. `LOW_POWER`: Reduced UI/Wi-Fi cadence, camera/AI off, periodic metrology logging.

## 6. Real-Time Resource Governor (5-State Hysteresis Protection)
`system_health` monitors internal SRAM, largest contiguous DMA block, PSRAM, task stack high-water marks, Core 0/1 CPU load, DSP execution latency vs $10.667\text{ ms}$, and dropped-sample counters. If pressure rises, it transitions with hysteresis through:
- `NORMAL` → `RESOURCE_WARNING` (throttle UI/WS frame rate) → `RESOURCE_CONSTRAINED` (reduce camera FPS / pause vision) → `PRECISION_PROTECTION` (suspend vision, AI, and optional plotting to guarantee zero-drop Core 1 metrology) → `RECOVERY`.

## 7. Portable Dual-Target Component Layout
Every portable C++17 component under `ESP32/components/` compiles both under **ESP-IDF v5.2+/v5.3+** (using `ESP_PLATFORM` and `esp-dsp` accelerations) and natively under **host MinGW `g++ -std=c++17`** so deterministic numerical, protocol, calibration, and AI/vision verification suites execute directly against the exact firmware source code.
