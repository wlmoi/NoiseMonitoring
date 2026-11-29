# SUARA Real-Time Resource Governor Verification Report

## Verified State Machine (`test_platform_and_ai.exe` P04)
Verified all 5 adaptive degradation states and hysteresis counters (`escalate_hysteresis_ticks = 2`, `recover_hysteresis_ticks = 4`):
1. **`NORMAL`**: Full multimodal operation (Core 1 metrology + Audio AI + Vision CV + Fast binary WS + Recording + MQTT).
2. **`RESOURCE_WARNING`** (DSP > 6.5 ms OR internal SRAM < 64 KiB OR PSRAM < 1 MiB): Throttles optional high-rate binary WS telemetry.
3. **`RESOURCE_CONSTRAINED`** (DSP > 8.2 ms OR internal SRAM < 40 KiB OR PSRAM < 512 KiB): Sheds camera/vision CV first.
4. **`PRECISION_PROTECTION`** (DSP > 9.5 ms OR internal SRAM < 24 KiB OR Core 1 CPU > 90%): Disables optional subsystems while strictly enforcing `core_metrology_protected = true`.
5. **`RECOVERY`** -> **`NORMAL`**: Requires 4 consecutive healthy ticks before re-enabling optional workloads.
