# Sally Air — QT Py air-quality dial 🥗🌬️

A palm-sized air-quality readout: an **Adafruit QT Py ESP32-S3** driving a
**0.96" 80×160 IPS ST7735** panel, with a **Bosch BMV080** PM2.5 particulate
sensor on the Qwiic bus.

## Wiring

Display (SPI) — QT Py pad → display pin:

| QT Py pad | Display pin | Notes |
|-----------|-------------|-------|
| `3V`      | VCC         | 3.3 V — **not** 5V |
| `GND`     | GND         | |
| `SCK`     | CK          | hardware SPI clock |
| `MO`      | SI          | MOSI |
| `A3`      | CS          | |
| `A2`      | DC          | |
| `A1`      | RST         | |
| `A0`      | BL          | backlight — driven HIGH in code |

BMV080 (I²C) goes on the **Qwiic / STEMMA QT** connector (`SDA`/`SCL`,
address `0x57`). Leave the display's `MI`/MISO unconnected — it's write-only.

## Two code paths, and why

| | Display | BMV080 sensor |
|---|---|---|
| **`circuitpython/`** | ✅ full UI, runs today | ❌ *no CircuitPython driver exists* — UI uses a simulated `read_air_quality()` |
| **`platformio/`** | ✅ | ✅ real PM1/PM2.5/PM10 via SparkFun's BMV080 library |

The BMV080's particle algorithm is a **closed pre-compiled Bosch blob** that
only links into Arduino / ESP-IDF C++. Stock CircuitPython can't call it, so
live particulate data is only available on the PlatformIO path. The CircuitPython
demo exists so you can bring up and iterate the **screen** immediately — the
`platformio/` sketch draws the identical layout with real sensor data.

> **Why PlatformIO over the Arduino IDE?** The BMV080 library depends on a
> pre-compiled Bosch blob plus SparkFun's Toolkit; PlatformIO pins exact
> versions and resolves that graph reproducibly, keeps the ESP32-S3 board
> config in one committed file, and builds headless from the CLI.

## Run the CircuitPython demo

1. Put CircuitPython on the QT Py ESP32-S3 (drag the `.uf2`/`.bin` per Adafruit's
   guide; the board mounts as `CIRCUITPY`).
2. Install the two display libraries onto the board:
   ```bash
   circup install adafruit_st7735r adafruit_display_text
   ```
   (`vectorio` and `terminalio` are built into the CircuitPython core.)
3. Copy `circuitpython/code.py` to the root of `CIRCUITPY` as `code.py`.
4. It runs on boot: brand-red header, a big PM2.5 number, and a colour band
   that cycles GOOD → MODERATE → SENSITIVE so you can see every state.

### If the image looks off

0.96" IPS clones vary between batches. In `code.py`:
- **Colour looks negative** → toggle `invert`.
- **1–2 px colour fringe on an edge** → nudge `colstart` (24–26) / `rowstart` (0–2).
- **Sideways or mirrored** → try `rotation` in `{0, 90, 180, 270}` and swap the
  `colstart`/`rowstart` pair.

## Run the PlatformIO demo (real sensor)

See [`platformio/README.md`](platformio/README.md) — it covers the one-time
Bosch SDK install (required to link), then `pio run -t upload -t monitor`.

## Status

- [x] CircuitPython display + air-quality UI (simulated data)
- [x] PlatformIO BMV080 real-data port (same layout) — needs Bosch SDK to link
