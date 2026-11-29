# SUARA ESP32-S3 Firmware Build Artifacts (ESP-IDF v5.3.2)

## Build Status: **TARGET BUILT (`idf.py set-target esp32s3 && idf.py build` SUCCEEDED — 0 Errors)**

- **Toolchain**: ESP-IDF `v5.3.2` (`xtensa-esp32s3-elf-g++ 13.2.0`, `esptool 4.14.0`)
- **Target**: ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100, 16 MiB Flash, 8 MiB Octal PSRAM)

## Archived Build Artifacts

| File | Flash Offset | Size (Bytes) | Notes |
|---|---:|---:|---|
| `bootloader.bin` | `0x0000` | 23,120 B | Second-stage ESP32-S3 bootloader (29% free) |
| `partition-table.bin` | `0x8000` | 3,072 B | Verified 16 MiB custom partition table (`partitions.csv`) |
| `ota_data_initial.bin` | `0xF000` | 8,192 B | Initial OTA slot selection (`ota_0`) |
| `suara_esp32s3.bin` | `0x20000` | 1,592,144 B | Main SUARA unified firmware (**62.0% of 4 MiB `ota_0` free**) |
| `flasher_args.json` | — | — | Exact `esptool` flash arguments (`--flash_mode dio --flash_size 16MB --flash_freq 80m`) |
| `suara_esp32s3.elf` | — | 24,615,904 B | Full debug ELF (local disk; excluded from compact ZIP) |
| `suara_esp32s3.map` | — | 16,407,955 B | Full GNU ld linker map (parsed in `ESP32/reports/LINKER_MAP_ANALYSIS.md`) |

## Quick Flash Command (Replace `COM9` With Your Port)

```powershell
python -m esptool --chip esp32s3 -p COM9 -b 460800 --before default_reset --after hard_reset write_flash `
  --flash_mode dio --flash_size 16MB --flash_freq 80m `
  0x0 artifacts\bootloader.bin `
  0x8000 artifacts\partition-table.bin `
  0xf000 artifacts\ota_data_initial.bin `
  0x20000 artifacts\suara_esp32s3.bin
```
