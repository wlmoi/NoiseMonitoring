# SUARA ESP32-S3 Build Verification Report

## Build Verification Verdict: **PASS — REAL ESP-IDF v5.3.2 TARGET BUILD SUCCEEDED (0 ERRORS)**

- **ESP-IDF Xtensa Target Build (`idf.py set-target esp32s3 && idf.py build`)**: **PASS — 0 errors** using ESP-IDF **v5.3.2** (`xtensa-esp32s3-elf-g++ 13.2.0`).
  - Main App Binary (`ESP32/artifacts/suara_esp32s3.bin`): **1,592,144 B** (`0x184b50`, **62.0% of 4 MiB `ota_0` free**)
  - Bootloader (`ESP32/artifacts/bootloader.bin`): **23,120 B** (29% free)
  - Partition Table (`ESP32/artifacts/partition-table.bin`): **3,072 B**
  - OTA Initial Data (`ESP32/artifacts/ota_data_initial.bin`): **8,192 B**
  - Static Internal DIRAM Used: **143,391 B / 341,760 B (42.0%)** — **198,369 B (193.7 KiB) static internal SRAM free**!
  - Octal PSRAM Static `.ext_ram.bss`: **147,352 B** (`CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY=y`).
- **Native Host C++17 Full-Firmware Build (`g++ 14.2.0 -std=c++17 -O2 -Wall -Wextra`)**: **PASS — 0 errors, 0 warnings** across ALL **35 / 35** components, `main/suara_app.cpp`, `selftest/`, Flash-resident AI/CV models, and `web/generated/web_assets_embed.h`.
- **Static ESP-IDF Project Audit (`verify_esp_idf_project.py`)**: **PASS — 0 issues**.
- **Overall Hardware Bring-Up Status**: **`SOFTWARE_BUILT_HARDWARE_PENDING`** (firmware target binaries built and verified; ESP32-S3 detected on `COM9` in TinyUSB CDC mode awaiting UART port / BOOT+RST download mode for flashing and live bench calibration).

## Real ESP-IDF Build Fixes Resolved During Target Compilation
1. Added `PRIV_REQUIRES espressif__esp-dsp` to `acoustic_math/CMakeLists.txt` and `fft_analyzer/CMakeLists.txt`.
2. Enabled `CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY=y` in `sdkconfig.defaults`, cutting `.dram0.bss` from `176,728 B` down to **`29,360 B`** (`28.67 KiB`) by moving `EXT_RAM_BSS_ATTR` buffers (`147,352 B`) into Octal PSRAM.
3. Added real ESP-IDF Wi-Fi STA event/IP/NVS/Kconfig/CLI support (`wifi scan/connect/save`) and dual-console UART0 + USB Serial/JTAG output.
