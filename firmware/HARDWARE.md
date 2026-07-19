# Sally Dial hardware map

## Target board

- Board: Axiometa Genesis Mini
- Hardware version: Version 1, Revision 2
- MCU: ESP32-S3 (ESP32-S3-MINI-1-N4R2)
- Flash: 4 MB
- PSRAM: 2 MB
- USB serial/JTAG: `/dev/cu.usbmodem101` on the development Mac

This document records the installed AX22 modules and their signal mapping for
the current (second) module layout. Firmware constants are defined in
`main/board.h`.

## Installed modules (current layout)

| Genesis slot | Module | Part number | Module signal | Genesis Mini GPIO | Firmware constant | Status |
| --- | --- | --- | --- | --- | --- | --- |
| Port 1 | Passive electromagnetic buzzer, MLT-8530 | AX22-0018 | PWM drive: IO1 | GPIO 3 | `PIN_BUZZER` | Verified (module schematic) |
| Port 2 | 0.96" IPS LCD, 160x80, 13-pin panel | AX22-0034 rev 2 | CS: IO0 | GPIO 7 | `PIN_LCD_CS` | Verified (module schematic) |
| Port 2 | " | " | RST: IO1 | GPIO 6 | `PIN_LCD_RST` | Verified (module schematic) |
| Port 2 | " | " | DC: IO2 | GPIO 5 | `PIN_LCD_DC` | Verified (module schematic) |
| Port 2 | " | " | MOSI / SCK: shared SPI | GPIO 12 / GPIO 14 | `PIN_LCD_MOSI` / `PIN_LCD_SCK` | Verified (module schematic) |
| Port 3 | DHT11 temperature/humidity sensor | AX22-0011 | Data: IO1 (10 kOhm pull-up) | GPIO 16 | `PIN_DHT11` | Verified (module schematic) |
| Port 4 | PDM microphone | unknown part no. | PDM clock: IO1 | GPIO 17 | `PIN_PDM_CLK` | Inferred — verify on device |
| Port 4 | " | " | PDM data: IO2 | GPIO 18 | `PIN_PDM_DATA` | Inferred — verify on device |
| — | Onboard user button (active low) | baseboard | — | GPIO 45 | `PIN_BUTTON` | Verified (Arduino variant + baseboard schematic) |
| — | Onboard RGB LED (WS2812-style) | baseboard | DIN | GPIO 21 | unused | Verified (baseboard schematic) |

The PDM microphone module has no published schematic in the Axiometa catalog
pages checked so far. Clock on IO1 / data on IO2 follows the AX22 convention
(IO1 = CS/PWM/Tx, IO2 = Rx) but must be confirmed by watching the serial log
on first flash. If the capture is silence or noise, swap `PIN_PDM_CLK` and
`PIN_PDM_DATA` in `main/board.h`.

## Genesis Mini port GPIO map

The baseboard exposes three slot-specific GPIO lines on each AX22 connector
(verified against the Genesis Mini baseboard schematic, MTX0013):

| Port | IO0 | IO1 | IO2 |
| --- | ---: | ---: | ---: |
| Port 1 | GPIO 4 | GPIO 3 | GPIO 2 |
| Port 2 | GPIO 7 | GPIO 6 | GPIO 5 |
| Port 3 | GPIO 9 | GPIO 16 | GPIO 15 |
| Port 4 | GPIO 1 | GPIO 17 | GPIO 18 |

Shared baseboard buses and controls:

| Function | GPIO |
| --- | ---: |
| I2C SDA | 10 |
| I2C SCL | 11 |
| SPI MOSI | 12 |
| SPI MISO | 13 |
| SPI SCK | 14 |
| Onboard RGB LED | 21 |
| Onboard user button | 45 |
| Battery sense | 8 |
| Battery enable | 46 |
| Battery status | 34 |

## Electrical and firmware behaviour

- AX22-0018 drives its buzzer through an onboard transistor from IO1. It is a
  passive buzzer and needs PWM; its specified resonant frequency is 2.7 kHz.
  Firmware drives it with LEDC PWM. It can produce tones but cannot reproduce
  speech; spoken replies require a speaker module.
- AX22-0034 is a 13-pin 0.96" IPS panel (ST7735-class controller, 160x80
  visible area with a 24-pixel row offset). The panel backlight is switched by
  an on-module S8050 transistor (`TFT_BL` net) and is not firmware-controlled.
  Firmware talks to it over the shared SPI bus at 10 MHz using `esp_lcd`
  panel-IO with a small built-in 5x7 font renderer.
- AX22-0011 exposes the DHT11 single-wire data line on IO1 with a 10 kOhm
  pull-up. Firmware bit-bangs the DHT11 protocol and polls roughly every
  2.5 seconds; readings feed the display footer and the upload metadata.
- The PDM microphone is captured with the ESP-IDF I2S PDM RX driver at
  16 kHz mono, 16-bit.

## Sally Dial interaction

1. Hold the onboard user button (GPIO 45).
2. Firmware shows "Listening" on the display and emits two 2.7 kHz beeps.
3. Firmware records up to six seconds from the Port 4 PDM microphone.
4. Releasing the button uploads a mono 16-bit, 16 kHz WAV file to the bridge,
   with `X-Device-Id`, `X-Temperature-C`, and `X-Humidity-Percent` headers
   from the latest DHT11 reading.
5. The bridge reply (`title` + `reply` JSON fields) is drawn on the display
   and three beeps confirm success.
6. A long low tone plus an error screen indicates a failure.

## Sources

- Genesis Mini official Arduino variant:
  https://github.com/espressif/arduino-esp32/blob/master/variants/axiometa_genesis_mini/pins_arduino.h
- Genesis Mini baseboard schematic (MTX0013, rev 1, 2026-02-19).
- AX22-0018 passive buzzer schematic:
  https://www.axiometa.io/products/passive-buzzer
- AX22-0034 IPS LCD 0.96 schematic (rev 2, 2025-04-30).
- AX22-0011 DHT11 schematic (rev 1, 2025-04-29).

## Validation record

- Firmware builds successfully with ESP-IDF 5.2.1
  (`sally-dial.bin` 0xe7eb0 bytes, 9% app-partition headroom).
- Buzzer, display, and DHT11 signal roles were read from the individual
  Axiometa module schematics; the PDM microphone assignment is the remaining
  inferred mapping.
- The previous layout (AX22-0050 button, AX22-0009 analog mic, AX22-0003
  encoder) was flashed and joined Wi-Fi successfully on this board
  (`MAC redacted`); the current layout has not yet been flashed.
- Next physical test: flash, confirm PDM capture in the serial log, confirm
  the display initializes (panel offset/orientation), and run the full
  voice -> bridge -> Claude -> display round trip.
