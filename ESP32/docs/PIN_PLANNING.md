# Hardware Pin Planning — ESP32-S3 WROOM N16R8 CAM (SKU ESP-0100)

> **Primary Reference**: See [`ESP32/pinplanning.md`](../pinplanning.md) for the complete GPIO 0–48 table, memory map (ROM / SRAM / 16 MiB QIO Flash / 8 MiB Octal PSRAM), 31-day storage budget, and bilingual bring-up checklist.
> **Verification Status**: **PROVISIONAL (ESP-0100 Standard N16R8 CAM Pinout)** — Onboard OV5640 and MicroSD trace continuity MUST be verified with a multimeter on the physical SKU ESP-0100 PCB prior to final soldering (`HARDWARE_BRINGUP.md`). All pin definitions are centralized in `ESP32/components/board_config/` with compile-time `static_assert` conflict checks.

## 1. Reserved & Restricted ESP32-S3-WROOM-1-N16R8 Pins

| GPIO Range / Pin | Hardware Function | Rule |
| :--- | :--- | :--- |
| **GPIO26 – GPIO32** | Internal 16 MiB SPI Flash | **HARD RESERVED — NEVER USE** |
| **GPIO33 – GPIO37** | Internal 8 MiB Octal PSRAM (OPI PSRAM on N16R8) | **HARD RESERVED — NEVER USE** (using any of GPIO33–37 breaks PSRAM / crashes boot!) |
| **GPIO19, GPIO20** | Native USB D- / D+ (Serial/JTAG Console & Flashing) | **RESERVED** for USB CDC/JTAG terminal & firmware flashing |
| **GPIO43, GPIO44** | UART0 TX / RX (ROM boot log & UART debug) | **RESERVED** for ROM/UART0 diagnostics |
| **GPIO0** | Boot strapping pin (LOW = download mode; internal pull-up) | **STRAPPING** — Optional manual Boot/User button only; never hold LOW across power-on |
| **GPIO3** | JTAG signal source strapping pin | **STRAPPING** — Avoid external strong pulls |
| **GPIO45** | `VDD_SPI` voltage strapping pin (LOW = 3.3 V, HIGH = 1.8 V) | **CRITICAL STRAPPING — NEVER PULL HIGH AT BOOT** (risks flash damage/boot failure on 3.3 V N16R8!) |
| **GPIO46** | Boot mode & ROM log strapping pin (internal pull-down) | **STRAPPING** — Leave unconnected |

## 2. Onboard Camera (OV5640) & MicroSD Assignments (ESP-0100 Provisional)

### OV5640 DVP Camera Interface

The board routes these signals to the camera FFC connector. Power off the board before seating the ribbon, and match its contact orientation to the connector and exact board revision. Verify the sensor module and connector against the physical board before soldering. The table lists **ESP32 GPIO numbers**, not ribbon contact numbers. The control and data GPIOs agree with the [Freenove camera signal map](https://docs.freenove.com/projects/fnk0102/en/latest/fnk0102/codes/Main/Preface.html#camera).

| Signal | GPIO | Direction | Notes |
| :--- | :---: | :--- | :--- |
| `CAM_XCLK` | **15** | Output (20 MHz) | Conflicts with legacy `edge.cpp` `I2S_SD=15` |
| `CAM_PCLK` | **13** | Input | Pixel clock |
| `CAM_VSYNC` | **6** | Input | Frame sync |
| `CAM_HREF` | **7** | Input | Line sync |
| `CAM_SIOD (SDA)` | **4** | Bidir (SCCB) | Conflicts with legacy `edge.cpp` `I2C_SDA=4` |
| `CAM_SIOC (SCL)` | **5** | Output (SCCB) | Conflicts with legacy `edge.cpp` `I2C_SCL=5` |
| `CAM_D0 (Y2)` | **11** | Input | DVP Data bit 0 |
| `CAM_D1 (Y3)` | **9** | Input | Conflicts with legacy `edge.cpp` `I2S_WS=9` |
| `CAM_D2 (Y4)` | **8** | Input | DVP Data bit 2 |
| `CAM_D3 (Y5)` | **10** | Input | Conflicts with legacy `edge.cpp` `BTN_DOWN=10` |
| `CAM_D4 (Y6)` | **12** | Input | DVP Data bit 4 |
| `CAM_D5 (Y7)` | **18** | Input | Conflicts with legacy `edge.cpp` `RXD2=18` |
| `CAM_D6 (Y8)` | **17** | Input | Conflicts with legacy `edge.cpp` `TXD2=17` |
| `CAM_D7 (Y9)` | **16** | Input | DVP Data bit 7 |
| `CAM_PWDN / RESET` | **−1** | N/A | Firmware assigns no GPIO. Check the board and camera module for their hardware handling. |

### Onboard 1-Bit SDMMC MicroSD Slot (Provisional)
| Signal | GPIO | Notes |
| :--- | :---: | :--- |
| `SD_CMD` | **38** | 1-bit SDMMC command |
| `SD_CLK` | **39** | Conflicts with legacy `edge.cpp` `I2S_SCK=39` |
| `SD_DATA0` | **40 on the reference slot** | SUARA leaves SDMMC disabled and does not assign D0. GPIO40 drives the INMP441 bit clock. Leave the card out during the camera and microphone bench test. |

## 3. Primary Acoustic Sensor — INMP441 Digital I2S Microphone (Conflict-Free)

| INMP441 Pin | ESP-0100 Pin | Electrical Requirement |
| :--- | :---: | :--- |
| **VDD** | **3.3 V** | Clean filtered 3.3 V rail (add local **100 nF ceramic + 10 µF bulk** decoupling right at INMP441 pins; optional ferrite bead; NEVER connect to 5 V!) |
| **GND** | **GND** | Short, low-impedance return tied to ESP-0100 GND star point |
| **SCK (BCLK)** | **GPIO40** | I2S0 Master Bit Clock ($48\text{ kHz} \times 64 = 3.072\text{ MHz}$); optional 33 Ω series damping resistor |
| **WS (LRCLK)** | **GPIO41** | I2S0 Master Word Select ($48.0\text{ kHz}$) |
| **SD (DOUT)** | **GPIO1** | I2S0 Data In + **MANDATORY external 100 kΩ pull-down resistor from SD to GND** (prevents floating random-bit garbage when tri-stated; see `Software/sekar.md`) |
| **L/R** | **GND or 3.3 V** | Tie to GND for left or 3.3 V for right. Firmware detects the active slot. |

*Wire length rule*: Keep INMP441 I2S leads **$\le 15\text{–}20\text{ cm}$**, twisted with GND return, routed physically away from the Wi-Fi PCB antenna and OV5640 ribbon cable.

## 4. Optional Expansion Peripherals

| Subsystem | Interface | Assigned GPIOs | Default State | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **INA219 Power Monitor & BME280/SHT3x Env Sensor** | Aux I2C (`I2C_NUM_1`) | **SDA = GPIO47**, **SCL = GPIO21** | Disabled | Isolated from camera SCCB (`GPIO4/5`) to prevent bus contention or camera timing stalls. Add 4.7 kΩ pull-ups to 3.3 V when populated. |
| **GPS Receiver (u-blox NEO-6M/7M)** | UART1 (`UART_NUM_1`) | **RX = GPIO14**, **TX = GPIO2** | Enabled in the SUARA GPS build | 9600 baud NMEA GGA/RMC. GPS TX goes to GPIO14, GPS RX to GPIO2 only if needed, with common GND and 3.3 V logic. Confirm the breakout supply separately. Legacy GPIO17/18 conflict with OV5640 D6/D5. |
| **Onboard Status RGB LED** | RMT / WS2812 | **GPIO48** | Optional (Provisional) | Common WS2812 pin on ESP32-S3-CAM boards; verify on physical ESP-0100 silkscreen before enabling. |
| **BOOT button** | Boot strapping | **GPIO0** | Board function only | Keep available for bootloader entry. SUARA assigns no application button. |

## 5. Legacy-to-ESP-0100 Pin Migration Summary
Legacy `edge.cpp` used GPIO3, 4, 5, 9, 10, 15, 17, 18 and 39 for other roles. Use the current table and `board_config.h` for wiring. The archived [GPIO matrix](GPIO_CONFLICT_MATRIX.csv) and [wiring diagram](WIRING_DIAGRAM.svg) can contain assignments from the earlier layout.

## 6. First power-on check

1. With power disconnected, seat the camera ribbon in its FFC socket, attach INMP441 and leave the MicroSD slot empty.
2. Power on using the board's USB data connector. Open Serial Monitor at 115200 baud. Run `diagnostics`, then `camera status` to check the probe. Run `camera capture` to confirm the sensor returns a frame.
3. Check `SUARA_1S` for `mic=SIGNAL`. With GPS attached, run `gps status` and verify that `NMEA_OK` increases before waiting for a fix.
4. Record the PCB revision, sensor marking and successful frame capture before starting the FPS or classifier audit.
