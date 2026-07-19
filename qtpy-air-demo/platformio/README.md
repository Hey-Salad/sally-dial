# Sally Air — PlatformIO (real BMV080 data)

Live air-quality dial on a **QT Py ESP32-S3** + **0.96" ST7735** display, reading
**PM1 / PM2.5 / PM10** from a **Bosch BMV080** over Qwiic. Same on-screen layout
as the CircuitPython demo, but with real particulate data.

## The one catch: the Bosch blob

SparkFun's BMV080 library links a **pre-compiled Bosch static library** that
SparkFun (and we) are not allowed to redistribute. You download it once from
Bosch and drop it in. It is **gitignored** — it never enters this public repo.

## Build & flash

```bash
cd qtpy-air-demo/platformio

# 1. Fetch Arduino libraries (Adafruit GFX/ST7735/BusIO, SparkFun BMV080 + Toolkit)
pio pkg install

# 2. Download the BMV080 SDK (accept Bosch's licence), unzip it, then:
#    https://www.bosch-sensortec.com/products/environmental-sensors/particulate-matter-sensor/bmv080/#documents
./install_bosch_sdk.sh /path/to/unzipped/bmv080-sdk

# 3. Build, upload, watch serial
pio run -t upload -t monitor
```

`install_bosch_sdk.sh` copies, into the fetched SparkFun library:
- `bmv080.h`, `bmv080_defs.h` → `src/sfTk/`
- `lib_bmv080.a`, `lib_postProcessor.a` (the **esp32s3** variants) → `src/esp32s3/`

If you `pio pkg update` or wipe `.pio/`, re-run the script — the blob lives in
`.pio/libdeps`, which is regenerated.

## Wiring

Display (SPI): `CS→A3  DC→A2  RST→A1  CK→SCK  SI→MO  BL→A0  VCC→3V  GND→GND`
Sensor (I2C): Qwiic / STEMMA QT connector (`SDA`/`SCL`), address `0x57`.

## If the screen looks off

These IPS clones vary. In `src/main.cpp` `setup()`:
- **Negative colours** → flip `tft.invertDisplay(true/false)`.
- **Sideways / mirrored** → `tft.setRotation(1)` or `3`.
- **Offset / fringe** → try `tft.initR(INITR_MINI160x80_PLUGIN)` instead of
  `INITR_MINI160x80`.

## Board id

Defaults to `adafruit_qtpy_esp32s3_nopsram`. If yours is the 8MB/2MB-PSRAM
version, switch to `adafruit_qtpy_esp32s3_n4r2` in `platformio.ini`
(`pio boards qtpy esp32s3` lists the exact ids).
