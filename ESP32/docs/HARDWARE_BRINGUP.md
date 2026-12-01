# Hardware Bring-Up Guide — ESP-0100 + INMP441 + OV5640

Execute these steps **in strict order** on every newly assembled ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100) unit before trusting any acoustic measurement or starting calibration.

## Phase 1 — Visual & Cold Continuity Inspection (Power OFF)
1. **Solder Inspection (CRITICAL)**: Inspect all 6 header pins on the INMP441 breakout board under magnification. Every pin (`VDD`, `GND`, `SCK`, `WS`, `SD`, `L/R`) MUST have a bright, solid solder fillet. Push-through un-soldered headers were a confirmed root cause of intermittent failures in `Software/sekar.md`.
2. **Mandatory 100 kΩ Pull-Down**: Verify a $100\text{ k}\Omega$ resistor is soldered between `INMP441 SD (GPIO42)` and `GND`.
3. **Decoupling Capacitors**: Verify $100\text{ nF}$ + $10\,\mu\text{F}$ across `INMP441 VDD` and `GND` close to the module.
4. **Pin-to-Pin Continuity**: Using multimeter continuity mode (power disconnected):
   - `INMP441 VDD` → `ESP-0100 3V3` (CONFIRM zero continuity to `5V`!)
   - `INMP441 GND` → `ESP-0100 GND`
   - `INMP441 L/R` → `INMP441 GND` (0 Ω)
   - `INMP441 SCK` → `GPIO41`
   - `INMP441 WS` → `GPIO1`
   - `INMP441 SD` → `GPIO42`
   - Confirm **NO** external wire is connected to Flash (`GPIO26–32`), Octal PSRAM (`GPIO33–37`), or `GPIO45` (`VDD_SPI` strapping).
5. **ESP-0100 Provisional Pinout Verification**: Verify on your physical SKU ESP-0100 board silkscreen/continuity that onboard OV5640 and MicroSD traces match `PIN_PLANNING.md` (`SD_CMD=38, SD_CLK=39, SD_DATA0=40`; OV5640 `XCLK=15, PCLK=13, VSYNC=6, HREF=7, SDA=4, SCL=5, D0-D7=11,9,8,10,12,18,17,16`). If your board revision differs, update `components/board_config/` before flashing.

## Phase 2 — Firmware Build, Flash & POST Verification
1. Connect a clean **$5.0\text{ V} \ge 2.0\text{ A}$** USB-C data cable to the ESP-0100 USB port (`GPIO19/20`).
2. From `ESP32/` in PowerShell (with ESP-IDF v5.2+/v5.3+ installed):
   ```powershell
   .\setup.ps1
   .\build.ps1
   .\flash.ps1 -Port COMx
   .\monitor.ps1 -Port COMx
   ```
3. Verify boot logs confirm:
   - `ESP32-S3` dual-core at **240 MHz**
   - **16 MiB Flash** and **8 MiB Octal PSRAM** (`SPIRAM_MODE_OCT`) initialized cleanly
   - `POST` passes (`health` command)
   - `audio_driver` I2S0 initialized at `48000 Hz` without error (`ESP_OK`)
   - `camera_driver` reports `OV5640 READY` (or graceful `CAMERA_UNAVAILABLE` if camera ribbon is unseated)

## Phase 3 — Live Electrical & I2S Signal Verification
1. **Multimeter DC Checks (Power ON, Firmware Running)** measured directly at the INMP441 pins relative to GND:
   - `VDD`: **$3.25\text{–}3.35\text{ V}$** steady
   - `L/R`: **$0.00\text{ V}$**
   - `SCK (GPIO41)`: **$\approx 1.60\text{–}1.70\text{ V}$ DC** (50% duty $3.072\text{ MHz}$ clock)
   - `WS (GPIO1)`: **$\approx 1.60\text{–}1.70\text{ V}$ DC** (50% duty $48\text{ kHz}$ clock)
   - *(0 V or 3.3 V on SCK/WS indicates missing clock or wiring open!)*
2. **Run Terminal Diagnostics**:
   ```text
   selftest
   audio status
   slm status
   resource status
   ```
   - `selftest` MUST pass all digital Category A checks.
   - `audio status` MUST show:
     - `zeros_pct == 0.0%`
     - `bit_flip_spikes == 0`
     - `samples_lost == 0`, `dma_overruns == 0`
     - `lag1_corr > 0.85` when clapping/speaking or playing a $1\text{ kHz}$ tone
     - Quiet-room raw RMS near **$-87\text{ to }-75\text{ dBFS}$** ($\approx 35\text{–}47\text{ dBA}$ in Mode A)

## Phase 4 — Subsystem Checks (Web UI, MicroSD, Camera, Wi-Fi Coexistence)
1. Connect browser to `http://suara.local` (or `http://192.168.4.1` in SoftAP mode) and verify live 31-band, FFT, and waveform charts update smoothly with zero JS errors.
2. Insert a FAT32 Class 10 MicroSD card, verify `storage status`, record a 10-second PCM24 WAV clip, download it, and verify clean audio playback on a PC without clicks or dropouts.
3. Verify OV5640 QVGA preview on the Vision tab (if camera is installed).
4. **Coexistence Check**: Compare quiet-room noise floor between `PRECISION_SLM` mode (camera off) and `FULL_MULTIMODAL` mode (Wi-Fi + OV5640 active). If noise rises $> 1.5\text{ dB}$, improve INMP441 VDD RC/ferrite filtering and I2S cable routing per [ELECTRICAL_NOISE_MITIGATION.md](ELECTRICAL_NOISE_MITIGATION.md).
5. Proceed to Mode B / Mode C calibration per [CALIBRATION_SOP.md](../measurement_protocols/CALIBRATION_SOP.md).
