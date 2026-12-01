# SUARA Static Memory Analysis Report (Real ESP-IDF v5.3.2 Linker Data)

> **Basis**: Real Xtensa ESP32-S3 `esp_idf_size` & `ESP32/artifacts/suara_esp32s3.map` from ESP-IDF v5.3.2 (`xtensa-esp32s3-elf-g++ 13.2.0`), combined with host `sizeof()` measurements (`ESP32/evidence/platform_sizeof_footprint.json`).

## Real ESP32-S3 Static Section Totals (`suara_esp32s3.map`)
| Memory Section | Address | Measured Size (Bytes) | Size (KiB) | Notes |
|---|---|---:|---:|---|
| `.iram0.vectors` | `0x40374000` | 1,027 | 1.00 | Interrupt vectors |
| `.iram0.text` | `0x40374404` | 98,007 | 95.71 | IRAM-resident ISRs & Wi-Fi/FreeRTOS hot code |
| `.dram0.data` | `0x3fc9c300` | 31,380 | 30.64 | Initialized internal DRAM |
| `.dram0.bss` | `0x3fca3d98` | 29,360 | 28.67 | Zero-initialized internal DRAM (after PSRAM offload!) |
| **Total DIRAM Used** | — | **143,391 / 341,760** | **140.03 / 333.75** | **42.0% used — 198,369 B (193.7 KiB) static free!** |
| `.ext_ram.bss` | `0x3c170000` | 147,352 | 143.90 | Static Octal PSRAM BSS (`CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY=y`) |
| `.flash.text` | `0x42000020` | 1,142,816 | 1116.03 | XIP Flash code |
| `.flash.rodata` | `0x3c120120` | 318,552 | 311.09 | Includes gzipped Web UI (55.60 KiB) + RF-16/RF-12 models (36.3 KiB) |

## Two Critical DRAM Savings Verified in Linker Output
1. Relocating `AcousticEngine` (508,096 B) from `SuaraApp` value storage to PSRAM shrank `sizeof(SuaraApp)` from `547,480 B` -> **`20,240 B` (19.77 KiB)**.
2. Enabling `CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY=y` reduced real `.dram0.bss` from `176,728 B` -> **`29,360 B` (28.67 KiB)**, placing `147,352 B` into Octal PSRAM!
