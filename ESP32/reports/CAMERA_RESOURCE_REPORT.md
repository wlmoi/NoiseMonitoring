# SUARA OV5640 Camera & Vision Resource Budget Report

## 1. Hardware & Framebuffer Architecture (ESP-0100 ESP32-S3 N16R8 CAM)
- **Image Sensor**: Onboard **OV5640** 5 MP DVP parallel sensor (provisional pin map verified in `docs/PIN_PLANNING.md`: `XCLK=15, PCLK=13, VSYNC=6, HREF=7, SDA=4, SCL=5, D0..D7=11,9,8,10,12,18,17,16`).
- **Metrology Non-Interference Rule**: OV5640 operates strictly on **PSRAM single framebuffer (`fb_count = 1`, `CAMERA_FB_IN_PSRAM`)** at reduced **QVGA (`320x240`)** resolution with modest XCLK (10–16 MHz) to prevent PSRAM/DMA bus contention against Core 1 I2S0 48 kHz audio DMA (internal SRAM).

## 2. Camera Framebuffer & Vision Pipeline Memory Budget
| Buffer | Dimensions / Format | Bytes | Location | Purpose |
|---|---|---:|---|---|
| OV5640 Capture FB (`fb_count=1`, QVGA Grayscale) | 320 x 240 x 1 B | 76,800 B (75.0 KiB) | Octal PSRAM | Raw camera capture (`PIXFORMAT_GRAYSCALE`) or JPEG preview (~12–25 KiB) |
| Downsampled Analysis Frame | 160 x 120 x 1 B | 19,200 B (18.75 KiB) | Octal PSRAM | 2x2 box-averaged input to `VisionClassifier::process_frame()` |
| `VisionWorkingBuffers` | 6 planes @ 160x120 | 134,400 B (131.25 KiB) | Octal PSRAM | `bg_model`, `bg_edge`, `prev_frame`, `fg_mask`, `morph_tmp`, `label_map` |
| `VisionClassifier` + `ObjectTracker` state | Structs | 2,288 B (2.23 KiB) | Internal SRAM | Tracker table (`24` tracks) & classifier handle |
| JPEG Web Preview Buffer (on-demand `/api/camera/frame`) | QVGA JPEG Q12–15 | ~16,384 B (16.0 KiB) | Octal PSRAM | Encoded only when web client views Live/Vision page |
| **Total Camera + Vision Memory** | — | **~249,072 B (~243.2 KiB)** | **99.1% PSRAM / 0.9% SRAM** | **< 3.0% of 8 MiB Octal PSRAM** |

## 3. Frame Rate, CPU & Bus Bandwidth Budget
| Operating Mode | Target FPS | Downsample + Vision + Tracker (Est. ESP32-S3) | Core 0 CPU Load | PSRAM Read/Write Bandwidth | Audio Core 1 Impact |
|---|---:|---:|---:|---:|---|
| `FULL_MULTIMODAL` (Normal) | **5 FPS** | ~1.2 ms downsample + ~13.4 ms vision + ~0.05 ms tracker = **~14.7 ms/f** | **~7.3%** | ~1.5 MB/s (< 2% of Octal PSRAM ~80 MB/s) | Zero (Core 1 + Internal DMA SRAM isolated) |
| `RESOURCE_WARNING` (Governor) | **2 FPS** | ~14.7 ms/f (`edge_scan_interval=10`) | **~2.9%** | ~0.6 MB/s | Zero |
| `PRECISION_SLM` / `RESOURCE_CONSTRAINED` | **0 FPS** | Vision disabled (`VisionOperatingMode::DISABLED`) | **0.0%** | 0 MB/s | Zero |

## 4. Camera Power, Thermal & Graceful Degradation Considerations
1. **Power Draw**: Active OV5640 adds ~90–140 mA at 3.3 V (~0.30–0.46 W); during `PRECISION_SLM` or `LOW_POWER_MONITORING`, placing OV5640 in SCCB software standby (`0x3008` sleep bit) eliminates camera draw without reflashing.
2. **Graceful `CAMERA_UNAVAILABLE` Handling**: If OV5640 fails I2C probe at POST or is absent/disabled, `VisionClassifier` returns `frame_valid = false`, `SensorFusion` seamlessly operates in `ACOUSTIC_ONLY` mode, and web API `/api/camera/frame` returns explicit `503 CAMERA_UNAVAILABLE` rather than stale or fabricated frames.
3. **Stationary Vehicle & Lighting Robustness**:
   - Periodic Sobel edge scan (`edge_scan_interval = 5`, i.e., 1 Hz at 5 FPS) ensures stopped vehicles at traffic intersections are NOT absorbed into the running-average background model.
   - `max_blob_area_px = 9600` (50% of 160x120 frame) rejects sudden global auto-exposure/cloud illumination jumps from generating false vehicle counts.
   - Hardware bench validation of actual OV5640 DMA timing, auto-exposure convergence, and PSRAM throughput on the physical ESP-0100 board remains **`HARDWARE_PENDING`**.
