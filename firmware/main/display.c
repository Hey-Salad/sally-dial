#include "display.h"
#include "board.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_err.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"

static const char *TAG = "display";
static esp_lcd_panel_io_handle_t s_io;
static bool s_ready;
static uint16_t *s_fb;

#define LCD_SPI_HOST SPI2_HOST
#define RGB565(r, g, b) ((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))

static const uint8_t init_cmds[][16] = {
    {0x01, 0x80, 150},
    {0x11, 0x80, 120},
    {0x3A, 1, 0x05},
    {0x36, 1, 0x60},
    {0x21, 0},
    {0x29, 0x80, 20},
};

static void tx_cmd(uint8_t cmd, const uint8_t *data, size_t len)
{
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_io, cmd, data, len));
}

static void set_window(int x0, int y0, int x1, int y1)
{
    uint8_t caset[] = {0x00, x0, 0x00, x1};
    uint8_t raset[] = {0x00, y0 + 24, 0x00, y1 + 24};
    tx_cmd(0x2A, caset, sizeof(caset));
    tx_cmd(0x2B, raset, sizeof(raset));
}

static void fill(uint16_t color)
{
    if (!s_ready) return;
    for (int i = 0; i < LCD_H_RES * LCD_V_RES; i++) s_fb[i] = __builtin_bswap16(color);
    set_window(0, 0, LCD_H_RES - 1, LCD_V_RES - 1);
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_color(s_io, 0x2C, s_fb, LCD_H_RES * LCD_V_RES * sizeof(uint16_t)));
}

static void rect(int x, int y, int w, int h, uint16_t color)
{
    if (!s_ready) return;
    if (x < 0 || y < 0 || x + w > LCD_H_RES || y + h > LCD_V_RES) return;
    uint16_t c = __builtin_bswap16(color);
    for (int row = 0; row < h; row++) {
        for (int col = 0; col < w; col++) s_fb[row * w + col] = c;
    }
    set_window(x, y, x + w - 1, y + h - 1);
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_color(s_io, 0x2C, s_fb, w * h * sizeof(uint16_t)));
}

static uint8_t glyph(char ch, int row)
{
    static const uint8_t font[][5] = {
        ['0']={0x3E,0x51,0x49,0x45,0x3E}, ['1']={0x00,0x42,0x7F,0x40,0x00},
        ['2']={0x42,0x61,0x51,0x49,0x46}, ['3']={0x21,0x41,0x45,0x4B,0x31},
        ['4']={0x18,0x14,0x12,0x7F,0x10}, ['5']={0x27,0x45,0x45,0x45,0x39},
        ['6']={0x3C,0x4A,0x49,0x49,0x30}, ['7']={0x01,0x71,0x09,0x05,0x03},
        ['8']={0x36,0x49,0x49,0x49,0x36}, ['9']={0x06,0x49,0x49,0x29,0x1E},
        ['A']={0x7E,0x11,0x11,0x11,0x7E}, ['B']={0x7F,0x49,0x49,0x49,0x36},
        ['C']={0x3E,0x41,0x41,0x41,0x22}, ['D']={0x7F,0x41,0x41,0x22,0x1C},
        ['E']={0x7F,0x49,0x49,0x49,0x41}, ['F']={0x7F,0x09,0x09,0x09,0x01},
        ['G']={0x3E,0x41,0x49,0x49,0x7A}, ['H']={0x7F,0x08,0x08,0x08,0x7F},
        ['I']={0x00,0x41,0x7F,0x41,0x00}, ['J']={0x20,0x40,0x41,0x3F,0x01},
        ['K']={0x7F,0x08,0x14,0x22,0x41}, ['L']={0x7F,0x40,0x40,0x40,0x40},
        ['M']={0x7F,0x02,0x0C,0x02,0x7F}, ['N']={0x7F,0x04,0x08,0x10,0x7F},
        ['O']={0x3E,0x41,0x41,0x41,0x3E}, ['P']={0x7F,0x09,0x09,0x09,0x06},
        ['Q']={0x3E,0x41,0x51,0x21,0x5E}, ['R']={0x7F,0x09,0x19,0x29,0x46},
        ['S']={0x46,0x49,0x49,0x49,0x31}, ['T']={0x01,0x01,0x7F,0x01,0x01},
        ['U']={0x3F,0x40,0x40,0x40,0x3F}, ['V']={0x1F,0x20,0x40,0x20,0x1F},
        ['W']={0x3F,0x40,0x38,0x40,0x3F}, ['X']={0x63,0x14,0x08,0x14,0x63},
        ['Y']={0x07,0x08,0x70,0x08,0x07}, ['Z']={0x61,0x51,0x49,0x45,0x43},
        [' ']={0,0,0,0,0}, ['.']={0,0x60,0x60,0,0}, [',']={0,0x40,0x20,0,0},
        [':']={0,0x36,0x36,0,0}, ['-']={0x08,0x08,0x08,0x08,0x08}, ['%']={0x63,0x13,0x08,0x64,0x63},
        ['?']={0x02,0x01,0x51,0x09,0x06}, ['/']={0x20,0x10,0x08,0x04,0x02},
    };
    if (ch >= 'a' && ch <= 'z') ch = (char)toupper((unsigned char)ch);
    if ((unsigned char)ch >= sizeof(font) / sizeof(font[0])) ch = '?';
    return font[(unsigned char)ch][row];
}

static void draw_char(int x, int y, char ch, uint16_t color, int scale)
{
    for (int col = 0; col < 5; col++) {
        uint8_t bits = glyph(ch, col);
        for (int row = 0; row < 7; row++) {
            if (bits & (1 << row)) rect(x + col * scale, y + row * scale, scale, scale, color);
        }
    }
}

static void draw_text(int x, int y, const char *text, uint16_t color, int scale, int max_chars)
{
    for (int i = 0; text && text[i] && i < max_chars; i++) {
        draw_char(x + i * 6 * scale, y, text[i], color, scale);
    }
}

void display_init(void)
{
    s_fb = heap_caps_malloc(LCD_H_RES * LCD_V_RES * sizeof(uint16_t), MALLOC_CAP_DMA);
    if (!s_fb) {
        ESP_LOGE(TAG, "no framebuffer");
        return;
    }

    spi_bus_config_t buscfg = {
        .sclk_io_num = PIN_LCD_SCK,
        .mosi_io_num = PIN_LCD_MOSI,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_H_RES * LCD_V_RES * sizeof(uint16_t),
    };
    esp_err_t err = spi_bus_initialize(LCD_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "spi init failed: %s", esp_err_to_name(err));
        return;
    }

    gpio_config_t rst = { .pin_bit_mask = 1ULL << PIN_LCD_RST, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&rst);
    gpio_set_level(PIN_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));

    esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = PIN_LCD_DC,
        .cs_gpio_num = PIN_LCD_CS,
        .pclk_hz = 10 * 1000 * 1000,
        .spi_mode = 0,
        .trans_queue_depth = 4,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_SPI_HOST, &io_config, &s_io));

    for (size_t i = 0; i < sizeof(init_cmds) / sizeof(init_cmds[0]); i++) {
        uint8_t cmd = init_cmds[i][0];
        uint8_t len = init_cmds[i][1];
        if (len & 0x80) {
            vTaskDelay(pdMS_TO_TICKS(init_cmds[i][2]));
            len &= 0x7F;
        }
        tx_cmd(cmd, len ? &init_cmds[i][2] : NULL, len);
    }
    s_ready = true;
    display_show(DISPLAY_BOOTING, "Sally", "Booting", NULL);
}

void display_show(display_mode_t mode, const char *title, const char *body, const dht11_reading_t *reading)
{
    if (!s_ready) {
        ESP_LOGI(TAG, "%s: %s", title ? title : "", body ? body : "");
        return;
    }
    uint16_t accent = RGB565(0, 180, 255);
    if (mode == DISPLAY_LISTENING) accent = RGB565(0, 255, 120);
    if (mode == DISPLAY_THINKING) accent = RGB565(255, 180, 0);
    if (mode == DISPLAY_ERROR) accent = RGB565(255, 60, 60);

    fill(RGB565(0, 0, 0));
    rect(0, 0, LCD_H_RES, 10, accent);
    draw_text(4, 18, title ? title : "SALLY", RGB565(255, 255, 255), 2, 12);
    draw_text(4, 42, body ? body : "", RGB565(210, 220, 230), 1, 25);

    char footer[32] = "";
    if (reading && reading->valid) {
        snprintf(footer, sizeof(footer), "%.1fC %.0f%%RH", reading->temperature_c, reading->humidity_percent);
    } else {
        snprintf(footer, sizeof(footer), "%s", DEVICE_ID);
    }
    draw_text(4, 70, footer, RGB565(130, 150, 160), 1, 25);
}
