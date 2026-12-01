# Power Budget & Battery Autonomy Analysis

> **Target Hardware**: ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100) + INMP441 + OV5640 + MicroSD + Optional INA219/GPS.  
> **Note**: Values below are **engineering estimates** based on Espressif ESP32-S3, OmniVision OV5640, and TDK INMP441 datasheets. Measure actual unit current draw with a calibrated ammeter or INA219 during `HARDWARE_BRINGUP.md`.

## 1. Subsystem Current Consumption Estimates (at 3.3 V / 5.0 V Input)

| Subsystem | Typical Active (mA @ 3.3 V) | Peak Transient (mA @ 3.3 V) | Notes |
| :--- | :---: | :---: | :--- |
| **ESP32-S3 Dual-Core @ 240 MHz + Octal PSRAM** | 85 – 120 mA | 140 mA | Continuous Core 1 DSP + Core 0 services |
| **Wi-Fi 2.4 GHz (STA / SoftAP + HTTP/WS/MQTT)** | 90 – 130 mA (avg) | 350 – 400 mA (TX bursts) | Short high-di/dt TX spikes require bulk capacitance |
| **OV5640 Camera (QVGA 320×240, 2–5 FPS)** | 60 – 110 mA | 150 mA | Can be paused in `PRECISION_SLM` / `LOW_POWER` modes |
| **INMP441 Digital MEMS Microphone** | 1.4 mA | 1.8 mA | Negligible load, but highly sensitive to VDD ripple |
| **MicroSD Card (1-bit SDMMC, 144 kB/s WAV write)** | 25 – 50 mA (write avg) | 120 mA (flash erase burst) | Idle ~1 mA when not recording |
| **Optional GPS (u-blox NEO-6M/7M)** | 45 mA | 67 mA | Disabled by default |
| **Optional INA219 + BME280** | 1.5 mA | 2.5 mA | Disabled by default |
| **Onboard 5 V → 3.3 V Regulator Overhead (LDO)** | — | — | Linear LDO dissipates $(5.0 - 3.3)\text{ V} \times I_{\text{total}}$ as heat! |

## 2. Operating Mode Power Profiles (Estimated at 5.0 V Supply)

| Operating Mode | Active Subsystems | Estimated Avg Current | Estimated Avg Power | Peak Surge Current |
| :--- | :--- | :---: | :---: | :---: |
| **`FULL_MULTIMODAL` (Default)** | Dual-core DSP + Wi-Fi + OV5640 + Edge AI + MQTT/Web | 310 – 420 mA | 1.55 – 2.10 W | ~750 – 850 mA |
| **`RECORDING` (WAV + SLM + Wi-Fi)** | Dual-core DSP + MicroSD WAV + Wi-Fi (camera off) | 250 – 330 mA | 1.25 – 1.65 W | ~650 mA |
| **`PRECISION_SLM`** | Dual-core DSP + Web/MQTT (camera & AI paused) | 200 – 270 mA | 1.00 – 1.35 W | ~550 mA |
| **`PRECISION_SLM` (Local SD Only, Wi-Fi Off)** | Dual-core DSP + Local Journal | 110 – 150 mA | 0.55 – 0.75 W | ~220 mA |
| **`LOW_POWER`** | Reduced UI/radio duty cycle, camera/AI off | 130 – 190 mA | 0.65 – 0.95 W | ~450 mA |

## 3. Supply Sizing & Brownout Prevention
- **Minimum 5 V Supply Rating**: **$5.0\text{ V} \ge 2.0\text{ A}$** clean, low-ripple adapter or regulated DC-DC battery pack. Under-rated USB ports ($500\text{ mA}$) or thin USB cables cause ESP32-S3 brownout resets during simultaneous Wi-Fi TX + OV5640 capture + MicroSD flush!
- **Local Decoupling**: Install a **$470\,\mu\text{F}$ low-ESR electrolytic capacitor** + **$100\text{ nF}$ ceramic** directly at the 5 V / GND power input to absorb Wi-Fi TX and MicroSD write transients.

## 4. Battery Runtime Projections (Using Legacy 87.76 Wh Pack Reference)
Legacy `edge.cpp` referenced an $87.759\text{ Wh}$ battery pack (usable ~85% = $74.6\text{ Wh}$ after converter efficiency and cutoff margin):
- **`FULL_MULTIMODAL` (~1.9 W avg)**: $\approx 39\text{ hours}$
- **`PRECISION_SLM` with Wi-Fi (~1.2 W avg)**: $\approx 62\text{ hours}$
- **`PRECISION_SLM` Local Logging Only (~0.65 W avg)**: $\approx 114\text{ hours}$
- **Compact 10,000 mAh / 3.7 V (37 Wh, ~30 Wh usable) Power Bank**: $\approx 15\text{ hours}$ (`FULL_MULTIMODAL`) or $\approx 25\text{ hours}$ (`PRECISION_SLM`).

## 5. Thermal Dissipation Note
An ESP-0100 using an onboard linear 3.3 V LDO (e.g., AMS1117-3.3) at $400\text{ mA}$ dissipates $1.7\text{ V} \times 0.4\text{ A} = 0.68\text{ W}$ in the regulator plus $\approx 1.3\text{ W}$ across the ESP32-S3 and OV5640. Inside a sealed outdoor enclosure under direct tropical sunlight, internal temperature can rise $15\text{–}25^\circ\text{C}$ above ambient. Use a **high-efficiency synchronous buck regulator (5 V → 3.3 V)** if enclosing continuously, ventilate or heatsink the ESP-0100, and thermally decouple the INMP441 on an external acoustic wand.
