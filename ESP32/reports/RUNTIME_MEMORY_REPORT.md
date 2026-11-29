# SUARA Runtime Memory & Dynamic Allocation Report

- **Static Internal SRAM Headroom Available at `app_main()` Entry**: **198,369 B (193.7 KiB)** verified from real ESP-IDF v5.3.2 linker output (`used_diram = 42.0%`).
- **Zero Hot-Path Heap Allocation**: Verified that `AcousticEngine::process_block()`, `AudioClassifier::classify()`, `VisionClassifier::process_frame()`, `ObjectTracker::update()`, `SensorFusion::push_*()`, and `WavRecorder::pushSamplesNonBlocking()` perform **zero `malloc`/`new` calls** in steady state.
- **Boot-Time Allocation Partitioning**:
  - **Octal PSRAM (8,192 KiB total)**: `.ext_ram.bss` (143.9 KiB) + `AcousticEngine` (496.2 KiB) + `VisionWorkingBuffers` (131.2 KiB) + OV5640 QVGA FB (~154 KiB) + `WavRecorder` 1.5 MiB buffer + ring (~1,600 KiB) = **~2.78 MiB / 8.00 MiB (34.8%)**, leaving **~5.22 MiB** free PSRAM.
  - **Internal SRAM (193.7 KiB available at boot)**: I2S DMA (18 KiB) + 7 FreeRTOS task stacks (46 KiB) + runtime Wi-Fi/lwIP control (~30 KiB with `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y`) -> **~99 KiB runtime internal SRAM headroom**.
- **On-Target Live Verification**: Live `heap_caps_get_free_size()` / `heap_caps_get_minimum_free_size()` check on physical COM9 hardware remains pending flash/boot capture.
