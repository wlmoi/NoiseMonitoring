# SUARA Concurrency, Core Affinity & Lock-Safety Report

## Dual-Core Isolation Architecture (ESP32-S3)
- **Core 1 (Dedicated Metrology Core)**: Runs `suara_audio_dsp` (priority 20). Owns `AudioDriver` and `AcousticEngine` exclusively — zero contention from Wi-Fi/lwIP/HTTPD/OV5640/MQTT tasks on Core 0.
- **Core 0 (Communications, Storage, AI & Vision Core)**: Runs Wi-Fi/lwIP, ESP HTTP Server/WebSocket, MQTT client, `DataLogger`, `WavRecorder` consumer, `AudioClassifier`, `VisionClassifier`/`ObjectTracker`/`SensorFusion`, `Terminal`, and `ResourceGovernor`.

## Shared-State Synchronization Audit
- **Audio -> Recorder**: Lock-free SPSC ring buffer (`WavRecorder::pushSamplesNonBlocking()`) prevents flash/SD latency from blocking Core 1 audio metrology.
- **Core 1 -> Core 0 Snapshot Handoff**: `SuaraApp::state_mtx_` guards brief `MeasurementRecord` copy (~4.2 KiB memcpy), never held across DSP computation or I/O.
- **Target Verification**: Multi-core FreeRTOS stress test on physical ESP32-S3 remains `HARDWARE_PENDING`.
