// SPDX-FileCopyrightText: 2026 HeySalad Payments Ltd
// SPDX-License-Identifier: MIT
//
// Sally Air — PlatformIO / Arduino demo for Adafruit QT Py ESP32-S3
// =================================================================
// 0.96" 80x160 IPS ST7735 (SPI) + Bosch BMV080 PM2.5 sensor (Qwiic / I2C).
//
// Real-data counterpart to ../circuitpython/code.py — same on-screen layout,
// but PM1 / PM2.5 / PM10 come live from the BMV080.
//
//   !! Before this LINKS you must add the Bosch BMV080 SDK blob to the fetched
//      SparkFun library (see README.md / install_bosch_sdk.sh). The blob is
//      Bosch-proprietary and is intentionally gitignored — it is never
//      committed to this public repo.
//
// Wiring
//   Display (SPI): CS->A3  DC->A2  RST->A1  CK->SCK  SI->MO(MOSI)  VCC/BL->3V
//   Sensor  (I2C): Qwiic / STEMMA QT connector (SDA/SCL), I2C address 0x57

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include "SparkFun_BMV080_Arduino_Library.h"

// --------------------------------------------------------------------------
// Display
// --------------------------------------------------------------------------
#define TFT_CS   A3
#define TFT_DC   A2
#define TFT_RST  A1

Adafruit_ST7735 tft = Adafruit_ST7735(&SPI, TFT_CS, TFT_DC, TFT_RST);

static const int W = 160;
static const int H = 80;

// HeySalad brand cherry red (#ED4C4C) and neutrals, as RGB565.
static uint16_t BRAND_RED, INK, DIM, BG;

// --------------------------------------------------------------------------
// Sensor
// --------------------------------------------------------------------------
SparkFunBMV080 bmv080;
#define BMV080_ADDR 0x57

// --------------------------------------------------------------------------
// Air-quality classification (US EPA PM2.5 breakpoints, ug/m3)
// --------------------------------------------------------------------------
struct Band { float upper; const char *name; uint8_t r, g, b; };

static const Band BANDS[] = {
    {12.0f,    "GOOD",      0x2E, 0xCC, 0x71},  // green
    {35.4f,    "MODERATE",  0xF1, 0xC4, 0x0F},  // yellow
    {55.4f,    "SENSITIVE", 0xE6, 0x7E, 0x22},  // orange
    {150.4f,   "UNHEALTHY", 0xE7, 0x4C, 0x3C},  // red
    {250.4f,   "VERY BAD",  0x9B, 0x59, 0xB6},  // purple
    {1e9f,     "HAZARD",    0x7D, 0x3C, 0x98},  // deep purple
};

static const Band &classify(float pm25) {
    for (const Band &b : BANDS) if (pm25 <= b.upper) return b;
    return BANDS[(sizeof(BANDS) / sizeof(BANDS[0])) - 1];
}

// --------------------------------------------------------------------------
// Drawing
// --------------------------------------------------------------------------
static void drawChrome() {
    tft.fillScreen(BG);
    tft.fillRect(0, 0, W, 16, BRAND_RED);
    tft.setTextColor(ST77XX_WHITE);
    tft.setTextSize(1);
    tft.setCursor(5, 5);
    tft.print("SALLY AIR");
    tft.setTextColor(tft.color565(0xFF, 0xE1, 0xE1));
    tft.setCursor(92, 5);
    tft.print("PM2.5 ug/m3");
}

// Redraw only the dynamic regions each update to limit flicker.
static void drawReadings(float pm1, float pm25, float pm10, bool obstructed) {
    const Band &b = classify(pm25);
    uint16_t col = tft.color565(b.r, b.g, b.b);

    // Big PM2.5 number
    tft.fillRect(0, 20, 108, 60, BG);
    tft.setTextColor(col);
    tft.setTextSize(3);
    tft.setCursor(8, 26);
    tft.printf("%3.0f", pm25);

    // Status word
    tft.setTextSize(2);
    tft.setCursor(8, 58);
    tft.print(obstructed ? "OBSTRUCT" : b.name);

    // Colour chip
    tft.fillRect(112, 20, 44, 40, col);

    // PM1 / PM10 secondary readout
    tft.fillRect(110, 62, 50, 18, BG);
    tft.setTextColor(DIM);
    tft.setTextSize(1);
    tft.setCursor(110, 64);
    tft.printf("PM1 %3.0f", pm1);
    tft.setCursor(110, 72);
    tft.printf("PM10%3.0f", pm10);
}

static void banner(const char *line1, const char *line2) {
    tft.fillScreen(BG);
    tft.setTextColor(INK);
    tft.setTextSize(1);
    tft.setCursor(4, 30);
    tft.print(line1);
    if (line2) { tft.setCursor(4, 44); tft.print(line2); }
}

// --------------------------------------------------------------------------
void setup() {
    Serial.begin(115200);

    // Display. INITR_MINI160x80 targets these 0.96" 160x80 panels; IPS clones
    // need colour inversion on. If the image is negative/mirrored/offset, try
    // INITR_MINI160x80_PLUGIN, toggle invertDisplay(), or setRotation(1/3).
    SPI.begin(SCK, MISO, MOSI);
    tft.initR(INITR_MINI160x80);
    tft.setRotation(3);
    tft.invertDisplay(true);

    BRAND_RED = tft.color565(0xED, 0x4C, 0x4C);
    INK       = ST77XX_WHITE;
    DIM       = tft.color565(0x82, 0x96, 0xA0);
    BG        = ST77XX_BLACK;

    banner("SALLY AIR", "starting sensor...");

    // Sensor on the Qwiic bus.
    Wire.begin();
    if (!bmv080.begin(BMV080_ADDR, Wire)) {
        Serial.println("BMV080 not found at 0x57 — check the Qwiic cable / jumper.");
        banner("SENSOR NOT FOUND", "check Qwiic 0x57");
        while (true) delay(1000);
    }
    bmv080.init();
    if (bmv080.setMode(SF_BMV080_MODE_CONTINUOUS)) {
        Serial.println("BMV080 continuous mode.");
    } else {
        Serial.println("BMV080 setMode failed.");
    }

    drawChrome();
}

void loop() {
    if (bmv080.readSensor()) {
        float pm1  = bmv080.PM1();
        float pm25 = bmv080.PM25();
        float pm10 = bmv080.PM10();
        bool obstructed = bmv080.isObstructed();

        Serial.printf("PM1=%.1f PM2.5=%.1f PM10=%.1f%s\n",
                      pm1, pm25, pm10, obstructed ? " [obstructed]" : "");
        drawReadings(pm1, pm25, pm10, obstructed);
    }
    delay(100);
}
