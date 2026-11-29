# SUARA FreeRTOS Task Architecture & Stack Budget Report

| Task Name | Core | Priority | Configured Stack | Role & Real-Time Constraint |
|---|---:|---:|---:|---|
| `suara_audio_dsp` | Core 1 | 20 (Highest) | 8,192 B | I2S DMA read + 512-sample `AcousticEngine` metrology (10.667 ms hard deadline) |
| `suara_recorder` | Core 0 | 8 | 6,144 B | Non-blocking drain of WAV ring buffer to PSRAM/SD/HTTP |
| `suara_maint_1hz` | Core 0 | 7 | 6,144 B | 1 Hz journal append, MQTT enqueue, Resource Governor tick, WS metrics push |
| `suara_audio_ai` | Core 0 | 6 | 6,144 B | Native RF-16 acoustic classification on shared 31-band+FFT features |
| `suara_vision` | Core 0 | 5 | 8,192 B | OV5640 capture + 160x120 hybrid CV + ObjectTracker + SensorFusion (shed first by Governor) |
| `suara_cli` | Core 0 | 4 | 4,096 B | Dual-console UART0 / USB Serial/JTAG interactive terminal |
| `app_main` (watchdog) | Core 0 | 1 | 8,192 B | Boot init & 5 s supervisor loop (`CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192`) |
| **Total SUARA Tasks** | — | — | **47,104 B (46.0 KiB)** | Stack High-Water Mark (HWM) exposed via `tasks stack` & `/api/resources` |

*Note*: `AcousticEngine` is allocated in PSRAM heap rather than stack/DRAM; live `uxTaskGetStackHighWaterMark()` verification remains `HARDWARE_PENDING`.
