# SUARA 16 MiB Flash Partition & Measured Binary Utilization Report

## Verified Partition Table (`ESP32/partitions.csv` — 0 Overlaps, Fits 16 MiB Exact)

| Name | Type | Subtype | Offset | Size |
|---|---|---|---|---:|
| `nvs` | data | nvs | `0x009000` | 24 KiB (0.02 MiB) |
| `otadata` | data | ota | `0x00F000` | 8 KiB (0.01 MiB) |
| `phy_init` | data | phy | `0x011000` | 4 KiB (0.00 MiB) |
| `cal_nvs` | data | nvs | `0x012000` | 56 KiB (0.05 MiB) |
| `ota_0` | app | ota_0 | `0x020000` | 4,096 KiB (4.00 MiB) |
| `ota_1` | app | ota_1 | `0x420000` | 4,096 KiB (4.00 MiB) |
| `storage` | data | spiffs | `0x820000` | 7,168 KiB (7.00 MiB) |
| `models` | data | spiffs | `0xF20000` | 896 KiB (0.88 MiB) |

## Measured ESP-IDF v5.3.2 Binary Utilization (`ESP32/artifacts/`)
- **`suara_esp32s3.bin`**: **1,592,144 B (1.52 MiB)** inside 4.00 MiB `ota_0` -> **38.0% used, 62.0% (2.48 MiB) FREE**!
  - `.flash.text` (code): **1,142,816 B** (1116.03 KiB)
  - `.flash.rodata` (const data): **318,552 B** (311.09 KiB), including:
    - Embedded Web UI (`web_assets_embed.h`, 18 gzipped files): **55.60 KiB**
    - Native Audio RF-16 model (`suara_audio_rf_model.h`): **22.72 KiB**
    - Native Vision RF-12 model (`suara_vision_rf_model.h`): **13.58 KiB**
    - Verified A/C/Z & 31-band SOS coefficients: **~6.5 KiB**
- **`bootloader.bin`**: **23,120 B** (29% free)
- **`partition-table.bin`**: **3,072 B** | **`ota_data_initial.bin`**: **8,192 B**
