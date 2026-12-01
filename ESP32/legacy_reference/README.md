# Legacy Reference Archive (`New_Software.zip`)

This directory contains a **read-only** extraction of `New_Software.zip` (baseline commit `fe54b7f3ee8627b77874a162027933040d3878c8`) preserved strictly as reference evidence for the SUARA ESP32-S3 standalone migration.

- **Original archive**: `d:\NoiseMonitoring\NoiseMonitoring\New_Software.zip` (untouched)
- **Original working tree**: `d:\NoiseMonitoring\NoiseMonitoring\New_Software\` (untouched)
- **Extracted read-only reference**: `ESP32/legacy_reference/New_Software/`

## Key Audited Legacy Interfaces
- Legacy MQTT topic: `kebisingan/alat1` (QoS 1, 41 JSON fields: 10 scalar fields + 31 `freq_*` third-octave keys from `config/telemetry.py`).
- Legacy USB frame protocol: 24,032-byte frames (`0xAA55AA55` + `<II5f>` header + 6,000 `float32` samples + `0x55AA55AA`) every 125 ms from ESP32-S3 (`edge.cpp`) to Raspberry Pi (`main.py`).
- Legacy hardware pinout (`edge.cpp` on ESP32-S3-DevKitC-1-N8R2): I2S WS=9, SCK=39, SD=15; I2C SDA=4, SCL=5; GPS RX=18, TX=17; Buttons UP=3, DOWN=10. **Incompatible** with ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100) due to OV5640 and MicroSD pin conflicts — migrated in `ESP32/docs/PIN_PLANNING.md`.

For the full line-by-line engineering audit of all 14 legacy acoustic deficiencies, see [ACOUSTIC_CONSULTANT_AUDIT.md](../docs/ACOUSTIC_CONSULTANT_AUDIT.md) and [PYTHON_TO_CPP_MIGRATION.md](../docs/PYTHON_TO_CPP_MIGRATION.md).
