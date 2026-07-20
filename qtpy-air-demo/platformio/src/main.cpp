// SPDX-FileCopyrightText: 2026 HeySalad Payments Ltd
// SPDX-License-Identifier: MIT
//
// Sally Air — PlatformIO / Arduino demo for Adafruit QT Py ESP32-S3
// =================================================================
// 0.96" 80x160 IPS ST7735 (SPI) + Bosch BMV080 PM2.5 sensor (Qwiic / I2C).
//
// Real-data counterpart to ../circuitpython/code.py. Same on-screen layout.
//
// SENSOR IS A COMPILE-TIME TOGGLE:
//   * Default build  -> display-only, SIMULATED PM values. Compiles & flashes
//                       with no extra setup. Use this to bring up the screen.
//   * -DUSE_BMV080   -> real PM1/PM2.5/PM10 from the BMV080. Requires the Bosch
//                       SDK blob first (see README.md / install_bosch_sdk.sh).
//                       Uncomment the flag in platformio.ini once the blob is in.
//
// Wiring
//   Display (SPI): CS->A3  DC->A2  RST->A1  CK->SCK  SI->MO(MOSI)  BL->A0  VCC->3V
//   Sensor  (I2C): Qwiic / STEMMA QT connector (SDA/SCL), I2C address 0x57

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <math.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <Adafruit_NeoPixel.h>
#include <Fonts/FreeSansBold24pt7b.h>   // hero PM2.5 number

#if defined(USE_BMV080)
#include "SparkFun_BMV080_Arduino_Library.h"
SparkFunBMV080 bmv080;
#define BMV080_ADDR 0x57
#endif

// --------------------------------------------------------------------------
// Display pins (QT Py ESP32-S3 pads)
// --------------------------------------------------------------------------
#define TFT_CS   A3
#define TFT_DC   A2
#define TFT_RST  A1
#define TFT_BL   A0   // backlight (soldered to A0)

Adafruit_ST7735 tft = Adafruit_ST7735(&SPI, TFT_CS, TFT_DC, TFT_RST);

// Onboard NeoPixel — ambient air-quality glow. Independent of the display
// backlight, so it proves the firmware is alive even with BL unwired.
Adafruit_NeoPixel pixel(1, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

static const int W = 160;
static const int H = 80;

// HeySalad brand cherry red (#ED4C4C) and neutrals, as RGB565.
static uint16_t BRAND_RED, INK, DIM, BG;

// --------------------------------------------------------------------------
// Air-quality classification (US EPA PM2.5 breakpoints, ug/m3)
// --------------------------------------------------------------------------
// `mind` is the word that follows "MIND THE " in the header — a nod to the
// London Underground roundel, escalating with air quality.
struct Band { float upper; const char *name; const char *mind; uint8_t r, g, b; };

static const Band BANDS[] = {
    {12.0f,    "GOOD",      "AIR",   0x2E, 0xCC, 0x71},  // green
    {35.4f,    "MODERATE",  "HAZE",  0xF1, 0xC4, 0x0F},  // yellow
    {55.4f,    "SENSITIVE", "DUST",  0xE6, 0x7E, 0x22},  // orange
    {150.4f,   "UNHEALTHY", "SMOG",  0xE7, 0x4C, 0x3C},  // red
    {250.4f,   "VERY BAD",  "FUMES", 0x9B, 0x59, 0xB6},  // purple
    {1e9f,     "HAZARD",    "SMOKE", 0x7D, 0x3C, 0x98},  // deep purple
};

static const Band &classify(float pm25) {
    for (const Band &b : BANDS) if (pm25 <= b.upper) return b;
    return BANDS[(sizeof(BANDS) / sizeof(BANDS[0])) - 1];
}

// --------------------------------------------------------------------------
// Backlight — soldered to A0. Full on; nudge the duty for dimming if you like.
// --------------------------------------------------------------------------
static void backlightOn() {
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, HIGH);
    // For PWM dimming instead: analogWrite(TFT_BL, 0-255);
}

// --------------------------------------------------------------------------
// Reading source — real sensor or simulated ramp
// --------------------------------------------------------------------------
struct Air { float pm1, pm25, pm10; bool obstructed; };

static bool readAir(Air &a) {
#if defined(USE_BMV080)
    if (!bmv080.readSensor()) return false;   // no new data yet
    a.pm1  = bmv080.PM1();
    a.pm25 = bmv080.PM25();
    a.pm10 = bmv080.PM10();
    a.obstructed = bmv080.isObstructed();
    return true;
#else
    // Simulated: drift GOOD -> MODERATE -> SENSITIVE and back so every colour
    // band is visible without the sensor.
    float t = millis() / 1000.0f;
    a.pm25 = 20.0f + 22.0f * (0.5f + 0.5f * sinf(t / 6.0f));
    a.pm1  = a.pm25 * 0.72f;
    a.pm10 = a.pm25 * 1.35f;
    a.obstructed = false;
    return true;
#endif
}

// --------------------------------------------------------------------------
// Drawing
// --------------------------------------------------------------------------
static int gLastBand = -1;   // forces a header redraw on band change

// "MIND THE <word>" header — redrawn only when the band changes.
static void drawHeader(const Band &b) {
    tft.fillRect(0, 0, 132, 14, BRAND_RED);   // leave the SIM tag alone
    tft.setFont();                            // built-in 6x8
    tft.setTextSize(1);
    tft.setTextColor(ST77XX_WHITE);
    tft.setCursor(4, 4);
    tft.print("MIND THE ");
    tft.print(b.mind);
}

// Static chrome (bar fill, SIM tag, right-column caption) — drawn once.
static void drawChrome() {
    tft.fillScreen(BG);
    tft.fillRect(0, 0, W, 14, BRAND_RED);
    tft.setFont();
    tft.setTextSize(1);
#if !defined(USE_BMV080)
    tft.setTextColor(tft.color565(0xFF, 0xC9, 0xC9));
    tft.setCursor(139, 4);
    tft.print("SIM");              // reminder: simulated data
#endif
    tft.setTextColor(DIM);
    tft.setCursor(108, 18); tft.print("PM2.5");
    tft.setCursor(108, 28); tft.print("ug/m3");
    gLastBand = -1;                // header will draw on first reading
}

// Pick black or white text for legibility on a given band colour.
static uint16_t contrastOn(const Band &b) {
    uint32_t luma = (b.r * 299u + b.g * 587u + b.b * 114u) / 1000u;
    return luma > 140 ? ST77XX_BLACK : ST77XX_WHITE;
}

// Redraw only the dynamic regions each update to limit flicker.
static void drawReadings(const Air &a) {
    const Band &b = classify(a.pm25);
    uint16_t col = tft.color565(b.r, b.g, b.b);

    // --- Onboard NeoPixel glows the band colour (visible without backlight) ---
    pixel.setPixelColor(0, pixel.Color(b.r, b.g, b.b));
    pixel.show();

    // --- Header "MIND THE <word>" — only when the band changes ---
    int idx = (int)(&b - BANDS);
    if (idx != gLastBand) { drawHeader(b); gLastBand = idx; }

    // --- Hero PM2.5 number (big font, right-aligned) ---
    tft.fillRect(0, 15, 104, 43, BG);
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", (int)lroundf(a.pm25));
    tft.setFont(&FreeSansBold24pt7b);
    tft.setTextSize(1);
    tft.setTextColor(col);
    int16_t x1, y1; uint16_t w, h;
    tft.getTextBounds(buf, 0, 0, &x1, &y1, &w, &h);
    int16_t bx = 100 - (int16_t)w;      // right-align to x=100
    if (bx < 2) bx = 2;
    tft.setCursor(bx, 51);              // baseline
    tft.print(buf);
    tft.setFont();                      // back to built-in 6x8

    // --- Right column: live PM1 / PM10 ---
    tft.fillRect(106, 40, 54, 18, BG);
    tft.setTextSize(1);
    tft.setTextColor(INK);
    tft.setCursor(108, 42); tft.printf("PM1 %3d", (int)lroundf(a.pm1));
    tft.setCursor(108, 52); tft.printf("PM10%3d", (int)lroundf(a.pm10));

    // --- Bottom status band (glanceable colour) ---
    tft.fillRect(0, 60, W, H - 60, col);
    const char *word = a.obstructed ? "OBSTRUCTED" : b.name;
    tft.setTextColor(contrastOn(b));
    tft.setTextSize(2);
    int16_t tw = (int16_t)strlen(word) * 12;   // size-2 = 12px/char
    int16_t tx = (W - tw) / 2; if (tx < 0) tx = 0;
    tft.setCursor(tx, 63);
    tft.print(word);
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

    backlightOn();

    // Onboard NeoPixel (needs its power rail enabled on the QT Py ESP32-S3).
#ifdef NEOPIXEL_POWER
    pinMode(NEOPIXEL_POWER, OUTPUT);
    digitalWrite(NEOPIXEL_POWER, HIGH);
#endif
    pixel.begin();
    pixel.setBrightness(50);
    pixel.setPixelColor(0, pixel.Color(0, 0, 40));   // dim blue = booting
    pixel.show();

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

    banner("SALLY AIR", "starting...");

#if defined(USE_BMV080)
    Wire.begin();
    if (!bmv080.begin(BMV080_ADDR, Wire)) {
        Serial.println("BMV080 not found at 0x57 — check the Qwiic cable / jumper.");
        banner("SENSOR NOT FOUND", "check Qwiic 0x57");
        while (true) delay(1000);
    }
    bmv080.init();
    if (bmv080.setMode(SF_BMV080_MODE_CONTINUOUS))
        Serial.println("BMV080 continuous mode.");
    else
        Serial.println("BMV080 setMode failed.");
#else
    Serial.println("Display-only build (simulated PM). Define USE_BMV080 for the real sensor.");
    delay(400);
#endif

    drawChrome();
}

void loop() {
    Air a;
    if (readAir(a)) {
        Serial.printf("PM1=%.1f PM2.5=%.1f PM10=%.1f%s\n",
                      a.pm1, a.pm25, a.pm10, a.obstructed ? " [obstructed]" : "");
        drawReadings(a);
    }
    delay(100);
}
