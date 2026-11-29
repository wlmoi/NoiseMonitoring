# Electrical Noise, RF & Signal Integrity Mitigation

> **EMC Status**: **`IEC 61326-1 NOT_VERIFIED`**. The engineering practices below minimize conducted and radiated interference between Wi-Fi, OV5640 DVP video clocks, MicroSD writes, and the INMP441 I2S acoustic chain, and MUST be verified empirically via the quiet-box coexistence test in `BENCH_VERIFICATION_PROTOCOL.md`.

## 1. Primary Interference Threats on ESP-0100
1. **2.4 GHz Wi-Fi TX Current Bursts (350–400 mA)**: Sharp current pulses create voltage droop on the shared 3.3 V rail and ground bounce across jumper wires, coupling low-frequency clicks/buzz (beacon/packet cadence ~10–100 Hz) into the INMP441 analog-to-digital front end.
2. **OV5640 High-Speed DVP Clocks (`XCLK = 20 MHz`, `PCLK`, `D0..D7`)**: Fast digital edges radiate into nearby unshielded I2S wires or corrupt `I2S_SD` bit edges (causing $2^k$ single-sample spikes).
3. **Floating `I2S_SD` Tri-State Garbage**: Documented in `Software/sekar.md`—when the INMP441 tri-states `SD` on the inactive I2S slot (or on an intermittent solder joint), a floating input reads random bits that appear as a rising $+1\text{ dB/band}$ white-noise spectrum ($57\text{–}81\text{ dB}$!).
4. **MicroSD Flash Write Pulses (120 mA)**: Sudden rail transients during WAV sector flushes.

## 2. Mandatory Electrical Mitigations

### A. INMP441 Power Rail Filtering
- Place a **$100\text{ nF}$ X7R ceramic capacitor** in parallel with a **$10\,\mu\text{F}$ tantalum/MLCC capacitor** directly across `VDD` and `GND` at the INMP441 breakout pins (lead length $< 5\text{ mm}$).
- Insert a **ferrite bead** (e.g., $600\,\Omega\text{ @ }100\text{ MHz}$) or small RC filter ($10\,\Omega$ + $10\,\mu\text{F}$ — $1.4\text{ mA} \times 10\,\Omega = 14\text{ mV}$ drop, negligible!) in series with `VDD` feeding the INMP441 to isolate it from ESP32-S3 digital switching noise.
- For maximum laboratory quietness, power the INMP441 from a dedicated ultra-low-noise 3.3 V LDO (e.g., TPS7A2033 / AP2112K) fed from the 5 V rail.

### B. I2S Signal Integrity (`GPIO41 / GPIO1 / GPIO42`)
- **Mandatory 100 kΩ Pull-Down on `I2S_SD` (GPIO42 → GND)**: Directly recommended by the INMP441 datasheet. Ensures the inactive slot and disconnected mic read clean deterministic zeros (which `audio_integrity` immediately flags as dead-mic) rather than random floating white-noise garbage.
- **Soldered Connections Only**: Solder header pins permanently on the INMP441 breakout; avoid loose push-in Dupont jumpers (proven root cause of intermittent failures in `Software/sekar.md`).
- **Lead Length & Twisted-Pair Routing**: Keep `SCK`, `WS`, `SD`, `VDD`, `GND` bundle **$\le 15\text{–}20\text{ cm}$**. Twist `SCK` with `GND` and `SD` with `GND` (or use a shielded 4-conductor cable with shield grounded at the ESP-0100 end only).
- **Series Damping (Recommended)**: Add **$33\,\Omega$** series resistors at the ESP32-S3 source end of `SCK` (GPIO41) and `WS` (GPIO1) to dampen $3.072\text{ MHz}$ ringing and reduce RF emissions.
- **Physical Keep-Out**: Route I2S wiring **away** from the ESP32-S3 PCB antenna end and away from the OV5640 FPC ribbon cable.

### C. Star Grounding & Bulk Power Capacitance
- Connect the INMP441 `GND` and `L/R` pins directly to the ESP-0100 main ground reference without daisy-chaining through high-current peripherals (like GPS or external motors/relays).
- Place a **$470\,\mu\text{F}$ low-ESR capacitor** across `5V` and `GND` at the ESP-0100 power input to absorb Wi-Fi TX and SD card surges.

### D. Secondary I2C Bus Isolation
- Never share optional INA219 / BME280 traffic onto the OV5640 SCCB bus (`GPIO4/5`). Use dedicated `AUX_I2C` (`GPIO2/47`) with $4.7\text{ k}\Omega$ pull-ups to 3.3 V only when those sensors are populated.

## 3. Firmware-Assisted Coexistence Controls
- In `PRECISION_SLM` mode, firmware stops the OV5640 `XCLK` output completely, removing the 20 MHz camera clock noise source during critical low-level acoustic measurements.
- `audio_integrity` continuously checks for $2^k$ bit-flip spikes, zero-sample streaks, and abnormal lag-1 autocorrelation so wiring or EMI degradation is flagged immediately rather than silently corrupting telemetry.
