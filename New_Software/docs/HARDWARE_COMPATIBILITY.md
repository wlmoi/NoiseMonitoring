# Compatibility-sensitive hardware baseline

CRITICAL: Existing hardware pin mapping. Do not change without a hardware migration.

Source baseline: `fe54b7f`. Numbers below are ESP32 GPIO numbers, not physical
header positions. No Raspberry Pi physical pin mapping is specified in the code.

| Symbol | Original | Updated | Initialization / runtime purpose |
| --- | ---: | ---: | --- |
| I2C_SDA | 4 | 4 | `Wire.begin(I2C_SDA, I2C_SCL)`; INA219 data, bidirectional I2C |
| I2C_SCL | 5 | 5 | Same call; INA219 I2C clock, controller driven |
| I2S_WS | 9 | 9 | `ws_io_num`; master/RX word-select output |
| I2S_SCK | 39 | 39 | `bck_io_num`; master/RX bit-clock output |
| I2S_SD | 15 | 15 | `data_in_num`; microphone data input |
| RXD2 | 18 | 18 | Declared only; no GPS UART begin/read in this firmware |
| TXD2 | 17 | 17 | Declared only; no GPS UART begin/write in this firmware |
| BTN_UP | 3 | 3 | INPUT_PULLUP; digitalRead == LOW means pressed |
| BTN_DOWN | 10 | 10 | INPUT_PULLUP; digitalRead == LOW means pressed |

The I2S output pin remains `I2S_PIN_NO_CHANGE`. No new GPIO, pull mode, PWM,
ADC, interrupt, polarity, UART or GPS initialization is introduced.

## Exact firmware initialization order

1. `Serial.setTxBufferSize(32768)`
2. `Serial.begin(115200)`
3. `setCpuFrequencyMhz(80)`
4. `Wire.begin(I2C_SDA, I2C_SCL)`
5. `ina219.begin()`
6. `pinMode(BTN_UP, INPUT_PULLUP)`
7. `pinMode(BTN_DOWN, INPUT_PULLUP)`
8. `preferences.begin("audio-calib", false)`
9. `preferences.getFloat("multiplier", 1.0f)`
10. `mic_i2s_init()`: install driver, then set pins.

I2S stays MASTER | RX, 48000 Hz, 32-bit samples, only-left channel, I2S format,
level-1 interrupt, 8 DMA buffers of 512, APLL enabled, tx auto-clear false,
fixed MCLK 0. HardwareSerial(1) is constructed but never begun. Warmup stays
four blocks per USB reconnection; filter coefficients/order, calibration,
battery capacity/integration, button edge behavior, and timing remain exact.

## Pi and wire protocol

- Audio: `/dev/ttyACM0`, 115200, nonblocking read.
- GPS: `/dev/ttyAMA0`, 9600, one-second serial timeout. OS/device-tree UART
  routing is external to this repository; do not assume physical GPIO numbers.
- Frame: little-endian start marker 0xAA55AA55, uint32 timestamp, five float32
  values (latitude, longitude, calibration, battery, calibration mode), 6000
  float32 audio samples, end marker 0x55AA55AA. Header including start: 28 bytes;
  complete frame: 24032 bytes. Firmware location fields remain unused zeros.
- Real coordinates come only from the Pi's UART GPS. Shared state initially
  contains zero coordinates and invalid flag; a valid GGA fix updates it. Loss
  of fix retains the last known valid fix, as before. No expiry policy is added.
  The opt-in mapping recorder separately excludes fixes older than 15 seconds;
  this does not expire the shared state or change legacy MQTT coordinates.
- MQTT: localhost:1883, topic `kebisingan/alat1`, QoS 1, existing JSON fields,
  numeric coordinate representation and device identifier remain unchanged.

## Executable comparison

`tests/fixtures/compatibility_baseline.json` was captured before refactoring.
Tests compare all pin definitions, the entire firmware token hash (ignoring
comments/whitespace), original Python configuration expressions and public
signatures, and binary hardware asset hashes. Thus the firmware comparison
covers initialization order and runtime logic, not only pin numbers.
Do not regenerate the baseline to make a failing compatibility test pass.
