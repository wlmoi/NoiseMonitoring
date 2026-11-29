# SUARA ESP32-S3 Hardware Feasibility Assessment Report

## Verdict: **`SOFTWARE_BUILT_HARDWARE_PENDING`** (Real ESP-IDF v5.3.2 Target Firmware Built With Large Memory Headroom; Physical Flash/Bench Bring-Up Pending)

## Real Target Build Evidence (`ESP32/artifacts/suara_esp32s3.bin` + `suara_esp32s3.map`)
1. **Internal SRAM Proven Feasible (`42.0%` Static Utilization)**:
   - Real `esp_idf_size`: **`143,391 B / 341,760 B`** used (**`198,369 B` / `193.7 KiB` static internal SRAM free** at boot!).
   - `.dram0.bss` is only **`29,360 B` (28.67 KiB)** after relocating `AcousticEngine` to PSRAM heap and enabling `CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY=y` (`147,352 B` in `.ext_ram.bss`).
2. **Flash Proven Feasible (`38.0%` of 4 MiB `ota_0`)**:
   - Real `suara_esp32s3.bin` is **`1,592,144 B` (1.52 MiB)** — leaving **`62.0%` (2.48 MiB) free** in `ota_0` while supporting full dual-slot OTA (`ota_0` + `ota_1`), 7.0 MiB `storage`, and 56 KiB `cal_nvs`.
3. **Octal PSRAM Headroom**: Projected total runtime PSRAM usage is **~2.78 MiB / 8.00 MiB (34.8%)**, leaving > 5.2 MiB headroom.
4. **GPIO Conflict-Free Provisional Pin Map**: Compile-time `static_assert` verified cleanly under Xtensa `g++ 13.2.0` (`INMP441 SCK=41/WS=1/SD=42`, `OV5640`, `MicroSD 38/39/40`, zero overlap with Flash 26-32 / Octal PSRAM 33-37 / USB 19-20 / strapping 0,3,45,46).

## Remaining Physical Hardware Steps (Gate G21)
1. Flash `ESP32/artifacts/suara_esp32s3.bin` to connected ESP32-S3 (currently on `COM9` in TinyUSB CDC mode; switch to UART port or enter BOOT+RST download mode) and capture live `status`, `heap`, `psram`, `benchmark`, and `wifi scan`.
2. Probe ESP-0100 MicroSD/LED pin continuity and run physical IEC 60942 1 kHz 94 dB SPL acoustic calibration (Mode B).
3. Collect field audio/traffic datasets to upgrade AI/CV models from `SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED`.
