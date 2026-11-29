# SUARA Embedded Web UI Verification Report

## Automated Test Suite Results (`ESP32/evidence/web_tests.log`)
- `pytest ESP32/tests/web/test_web_assets.py`: **6 / 6 PASSED**
  1. `test_required_files_exist`: All 17 frontend assets + `pack_assets.py` + `generated/web_assets_embed.h` verified.
  2. `test_zero_external_cdn_or_frameworks`: **0** external CDN links, **0** third-party JS/CSS libraries.
  3. `test_html_structure_and_mandatory_landing_order`: Verified 1366x768 landing DOM hierarchy: Header (`IEC 61672 Class 1 Design Target`) -> Equal LAeq/LZeq/LCeq Primary Strip -> Secondary Metric Strip -> 31-Band 1/3-Octave Canvas -> 4096-pt FFT Canvas -> Min/Max Waveform Canvas + Docked WAV Recording Controls -> Lower AI/Camera/Events/Health/MQTT section + Collapsible Engineering Terminal Drawer.
  4. `test_metrology_guardrails_and_honesty`: Verified zero client-side Leq/SPL/FFT math, `--.-` / `DISCONNECTED` / `FACTORY ESTIMATE` states, persistent Web Audio Reference Signal SPL warning, and all 10 explicit evidence states in Standards Center.
  5. `test_js_syntax_raw_and_gzipped`: `node --check` passed on all raw AND gzip-decompressed JS bundles.
  6. `test_generated_header_compiles_cpp`: `web_assets_embed.h` compiled with `g++ -std=c++17 -Wall -Wextra -Werror` and runtime URI lookup passed (`/` -> `/index.html`).
- `node ESP32/tests/web/test_frontend_logic.mjs`: **PASSED** (null/NaN formatting & 16-byte LE binary WebSocket frame decoder).

## Embedded Flash Footprint
- Raw asset size: **208,983 B** (204.08 KiB)
- Gzipped embedded Flash size: **56,934 B (55.60 KiB)** across 18 entries (budget < 100 KiB -> **44.4% headroom**).
- *Note*: Live browser E2E rendering against physical ESP32-S3 SoftAP/STA HTTP server remains `HARDWARE_PENDING`.
