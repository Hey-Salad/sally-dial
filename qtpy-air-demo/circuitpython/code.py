# SPDX-FileCopyrightText: 2026 HeySalad Payments Ltd
# SPDX-License-Identifier: MIT
"""
Sally Air — CircuitPython demo for Adafruit QT Py ESP32-S3
============================================================

Renders a live air-quality dial on a 0.96" 80x160 IPS ST7735 panel
(AX220034 / SparkFun-style clone). This file drives the *display only*.

  IMPORTANT: the Bosch BMV080 particulate sensor has NO CircuitPython
  driver. Bosch ship the particle algorithm as a closed pre-compiled
  blob that only links into Arduino / ESP-IDF C++. So `read_air_quality()`
  below returns *simulated* PM values, letting the whole UI run today.
  For real sensor data, use the Arduino sketch in ../arduino (BMV080 +
  the SparkFun library). The on-screen layout is identical, so you can
  develop the UI here and swap in the real reading there.

Wiring (QT Py ESP32-S3 pads -> display):
  CK  -> SCK       SI -> MO (MOSI)
  CS  -> A3        DC -> A2         RST -> A1
  BL  -> A0        VCC -> 3V        GND -> GND
  (BMV080 goes on the Qwiic/STEMMA connector: SDA/SCL — Arduino side only.)

Libraries (install with: `circup install adafruit_st7735r adafruit_display_text`):
  adafruit_st7735r, adafruit_display_text   (vectorio + terminalio are built in)
"""

import time
import math
import board
import digitalio
import displayio
import terminalio
import vectorio
from adafruit_display_text import label
from adafruit_st7735r import ST7735R

# ---------------------------------------------------------------------------
# Backlight — soldered to A0. Turn it on before drawing or the screen is dark.
# For dimming, drive A0 with pwmio.PWMOut instead of a plain DigitalInOut.
# ---------------------------------------------------------------------------
backlight = digitalio.DigitalInOut(board.A0)
backlight.direction = digitalio.Direction.OUTPUT
backlight.value = True

# ---------------------------------------------------------------------------
# Display setup
# ---------------------------------------------------------------------------
displayio.release_displays()

spi = board.SPI()  # QT Py hardware SPI: SCK + MO (MOSI) + MI (MISO)
display_bus = displayio.FourWire(
    spi,
    command=board.A2,       # DC
    chip_select=board.A3,   # CS
    reset=board.A1,         # RST
    baudrate=24_000_000,
)

# 0.96" IPS panels are ST7735S and need colour INVERSION on.
# colstart / rowstart drift 24-26 / 0-2 between batches — if you see a
# 1-2px colour fringe on an edge, nudge these. If the image is mirrored or
# sideways, try rotation in {0, 90, 180, 270} and swap colstart/rowstart.
display = ST7735R(
    display_bus,
    width=160,
    height=80,
    colstart=26,
    rowstart=1,
    rotation=90,
    invert=True,
    bgr=True,
    auto_refresh=False,
)

W, H = 160, 80

# HeySalad brand cherry red for the accent.
BRAND_RED = 0xED4C4C
INK = 0xFFFFFF
DIM = 0x8296A0

# ---------------------------------------------------------------------------
# Air-quality classification (US EPA PM2.5 breakpoints, µg/m³)
# ---------------------------------------------------------------------------
# (upper_bound, label, colour)
AQ_BANDS = (
    (12.0,  "GOOD",       0x2ECC71),   # green
    (35.4,  "MODERATE",   0xF1C40F),   # yellow
    (55.4,  "SENSITIVE",  0xE67E22),   # orange
    (150.4, "UNHEALTHY",  0xE74C3C),   # red
    (250.4, "VERY BAD",   0x9B59B6),   # purple
    (10_000, "HAZARD",    0x7D3C98),   # deep purple
)


def classify(pm25):
    """Return (label, colour) for a PM2.5 concentration."""
    for upper, name, colour in AQ_BANDS:
        if pm25 <= upper:
            return name, colour
    return AQ_BANDS[-1][1], AQ_BANDS[-1][2]


# ---------------------------------------------------------------------------
# Sensor read — STUB. Replace with real BMV080 data on the Arduino side.
# ---------------------------------------------------------------------------
_t0 = time.monotonic()


def read_air_quality():
    """Simulated PM readings so the UI runs without the sensor.

    Returns a dict of PM1 / PM2.5 / PM10 in µg/m³. Swap the body for a real
    BMV080 read when you port this layout to Arduino (see ../arduino).
    """
    t = time.monotonic() - _t0
    # Gentle drift through GOOD -> MODERATE -> SENSITIVE and back so you can
    # watch every colour band on screen.
    pm25 = 20.0 + 22.0 * (0.5 + 0.5 * math.sin(t / 6.0))
    pm1 = pm25 * 0.72
    pm10 = pm25 * 1.35
    return {"pm1": pm1, "pm25": pm25, "pm10": pm10}


# ---------------------------------------------------------------------------
# Build the scene once, then just mutate text + colours in the loop.
# ---------------------------------------------------------------------------
root = displayio.Group()
display.root_group = root


def solid(color):
    pal = displayio.Palette(1)
    pal[0] = color
    return pal


# Black background
root.append(vectorio.Rectangle(pixel_shader=solid(0x000000), width=W, height=H, x=0, y=0))

# Header bar (brand red)
root.append(vectorio.Rectangle(pixel_shader=solid(BRAND_RED), width=W, height=16, x=0, y=0))
title = label.Label(terminalio.FONT, text="SALLY AIR", color=0xFFFFFF, x=5, y=8)
root.append(title)
units = label.Label(terminalio.FONT, text="PM2.5 ug/m3", color=0xFFE1E1, x=92, y=8)
root.append(units)

# Big PM2.5 value (scaled x3)
pm25_val = label.Label(terminalio.FONT, text="--", color=INK, scale=3, x=8, y=42)
root.append(pm25_val)

# Status word, coloured by band
status = label.Label(terminalio.FONT, text="----", color=DIM, scale=2, x=8, y=66)
root.append(status)

# Colour chip on the right, filled per band
chip_pal = solid(0x2ECC71)
chip = vectorio.Rectangle(pixel_shader=chip_pal, width=44, height=44, x=110, y=22)
root.append(chip)

# PM1 / PM10 secondary readouts
pm1_lbl = label.Label(terminalio.FONT, text="PM1  --", color=DIM, x=110, y=70)
root.append(pm1_lbl)

# ---------------------------------------------------------------------------
# Main loop
# ---------------------------------------------------------------------------
print("Sally Air demo running — display", W, "x", H)

while True:
    aq = read_air_quality()
    name, colour = classify(aq["pm25"])

    pm25_val.text = "{:>3.0f}".format(aq["pm25"])
    pm25_val.color = colour
    status.text = name
    status.color = colour
    chip_pal[0] = colour
    pm1_lbl.text = "PM1 {:>3.0f}\nPM10{:>3.0f}".format(aq["pm1"], aq["pm10"])

    display.refresh()
    time.sleep(0.25)
