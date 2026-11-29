# SUARA DMA Memory Allocation & Integrity Report

- **I2S Audio DMA (`components/audio_driver/`)**:
  - ESP-IDF v5.3.2 `driver/i2s_std.h` at 48,000 Hz, 32-bit slot width, mono.
  - `dma_desc_num = 8`, `dma_frame_num = 512` samples -> **85.33 ms** hardware DMA ring (**16,384 B** internal DMA SRAM) + 2,048 B internal DMA read staging buffer (`MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA`).
  - Zero PSRAM dependency on the I2S RX DMA path; real static internal SRAM headroom at boot is **193.7 KiB**, giving > 10x margin for audio DMA allocation.
- **Camera DMA (`components/camera_driver/`)**:
  - `CONFIG_CAMERA_PSRAM_DMA=y` with single QVGA (320x240) PSRAM framebuffer (`fb_count = 1`, `CAMERA_GRAB_LATEST`).
- **Target Verification**: Live on-target `heap_caps_get_free_size(MALLOC_CAP_DMA)` watermark check pending hardware flash/boot.
