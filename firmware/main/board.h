#pragma once
// Sally Dial — Axiometa Genesis Mini v1 rev2 (ESP32-S3) — current module layout.
// Canonical hardware documentation: ../HARDWARE.md
//   Port 1 = Passive buzzer             (drive=IO1/GPIO3, verified)
//   Port 2 = 0.96" IPS LCD              (SPI + CS=IO0/GPIO7, RST=IO1/GPIO6, DC=IO2/GPIO5, verified)
//   Port 3 = DHT11 temperature/RH       (data=IO1/GPIO16, verified)
//   Port 4 = PDM microphone             (clk=IO1/GPIO17, data=IO2/GPIO18, inferred)
//   MVP push-to-talk = onboard user button (GPIO45)
//
// Buzzer, display, and DHT11 signal roles verified from Axiometa schematics
// (AX22-0018, AX22-0034 rev2, AX22-0011). PDM mic assignment is not verified
// in public module docs yet; see HARDWARE.md.

#define PIN_BUTTON       45   // Onboard user button — active low
#define PIN_BUZZER       3    // Port1 IO1 — transistor-driven passive buzzer

#define PIN_LCD_CS       7    // Port2 IO0 — panel CS  (AX22-0034 J1 pin 7)
#define PIN_LCD_RST      6    // Port2 IO1 — panel RST (AX22-0034 J1 pin 6)
#define PIN_LCD_DC       5    // Port2 IO2 — panel DC  (AX22-0034 J1 pin 5)
#define PIN_LCD_MOSI     12   // Shared SPI MOSI
#define PIN_LCD_SCK      14   // Shared SPI SCK
#define PIN_LCD_MISO     13   // Shared SPI MISO, unused by LCD

#define PIN_DHT11        16   // Port3 IO1 — verified data line

#define PIN_PDM_CLK      17   // Port4 IO1 — inferred PDM clock
#define PIN_PDM_DATA     18   // Port4 IO2 — inferred PDM data

// ---- PDM clock/data swap knob ----------------------------------------------
// The Port 4 PDM microphone pinout is INFERRED (see HARDWARE.md): clk on IO1,
// data on IO2 follows the AX22 convention but is not confirmed on a schematic.
// If first-flash capture is silent or pure noise, the two lines are almost
// certainly reversed. Flip them WITHOUT editing driver code in either of two
// ways:
//   1. Change the line below to `#define PDM_SWAP_CLK_DATA 1`, or
//   2. Override at build time, no source edit:
//        idf.py build -DPDM_SWAP_CLK_DATA=1
//        (or add `-DPDM_SWAP_CLK_DATA=1` to CMake / an env one-liner)
// Report the confirmed order back to the firmware track so this default can be
// made canonical.
#ifndef PDM_SWAP_CLK_DATA
#define PDM_SWAP_CLK_DATA 1   // on-device test: swap=0 captured only silence ("[pause]" transcript); trying swapped order
#endif

#if PDM_SWAP_CLK_DATA
#define PDM_CLK_GPIO     PIN_PDM_DATA   // swapped: clock driven on IO2/GPIO18
#define PDM_DIN_GPIO     PIN_PDM_CLK    // swapped: data sampled on IO1/GPIO17
#else
#define PDM_CLK_GPIO     PIN_PDM_CLK    // default: clock on IO1/GPIO17
#define PDM_DIN_GPIO     PIN_PDM_DATA   // default: data on IO2/GPIO18
#endif

#define SAMPLE_RATE_HZ   16000
#define MAX_RECORD_SEC   6

#define DEVICE_ID        "sally-dial-genesis-mini-v1r2"

#define LCD_H_RES        160
#define LCD_V_RES        80
