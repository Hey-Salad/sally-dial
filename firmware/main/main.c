// Sally Dial — hold the onboard button, speak, release. Audio + DHT11 metadata -> bridge.
// Feedback: display states + buzzer tones.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "board.h"
#include "audio.h"
#include "dht11.h"
#include "display.h"
#include "net.h"

static const char *TAG = "sally";

// ---- buzzer (passive, driven by LEDC PWM) ----
#define LEDC_MODE     LEDC_LOW_SPEED_MODE
#define LEDC_TIMER    LEDC_TIMER_0
#define LEDC_CHANNEL  LEDC_CHANNEL_0

static void buzzer_init(void)
{
    ledc_timer_config_t t = {
        .speed_mode = LEDC_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER, .freq_hz = 2700, .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&t);
    ledc_channel_config_t ch = {
        .gpio_num = PIN_BUZZER, .speed_mode = LEDC_MODE, .channel = LEDC_CHANNEL,
        .timer_sel = LEDC_TIMER, .duty = 0, .hpoint = 0,
    };
    ledc_channel_config(&ch);
}

static void tone(int freq, int ms)
{
    ledc_set_freq(LEDC_MODE, LEDC_TIMER, freq);
    ledc_set_duty(LEDC_MODE, LEDC_CHANNEL, 512);
    ledc_update_duty(LEDC_MODE, LEDC_CHANNEL);
    vTaskDelay(pdMS_TO_TICKS(ms));
    ledc_set_duty(LEDC_MODE, LEDC_CHANNEL, 0);
    ledc_update_duty(LEDC_MODE, LEDC_CHANNEL);
}

static void beep_n(int n)
{
    for (int i = 0; i < n; i++) { tone(2700, 120); vTaskDelay(pdMS_TO_TICKS(90)); }
}
static void beep_error(void) { tone(400, 500); }

// ---- button (active low) ----
static bool button_down(void) { return gpio_get_level(PIN_BUTTON) == 0; }

static void io_init(void)
{
    gpio_config_t in = {
        .pin_bit_mask = 1ULL << PIN_BUTTON,
        .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&in);
}

static void json_value(const char *json, const char *key, char *out, size_t out_sz)
{
    out[0] = '\0';
    char needle[32];
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char *p = strstr(json, needle);
    if (!p) return;
    p = strchr(p + strlen(needle), ':');
    if (!p) return;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '"') return;
    p++;
    size_t n = 0;
    while (*p && *p != '"' && n + 1 < out_sz) {
        if (*p == '\\' && p[1]) p++;
        out[n++] = *p++;
    }
    out[n] = '\0';
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_LOGI(TAG, "Sally Dial starting");

    buzzer_init();
    io_init();
    dht11_init();
    display_init();
    audio_init();

    dht11_reading_t reading = dht11_read();
    display_show(DISPLAY_WIFI_CONNECTING, "Wi-Fi", "Connecting", &reading);
    if (!wifi_start()) {
        beep_error();
        ESP_LOGE(TAG, "no WiFi — check secrets.h");
        display_show(DISPLAY_ERROR, "Wi-Fi error", "Check secrets", &reading);
    } else {
        beep_n(1);  // ready chirp
        display_show(DISPLAY_READY, "Ready", "Hold button", &reading);
    }

    int64_t last_dht_ms = 0;
    while (1) {
        int64_t now_ms = esp_timer_get_time() / 1000;
        if (now_ms - last_dht_ms > 2500) {
            dht11_reading_t latest = dht11_read();
            if (latest.valid) reading = latest;
            last_dht_ms = now_ms;
        }

        if (button_down()) {
            // debounce
            vTaskDelay(pdMS_TO_TICKS(30));
            if (!button_down()) continue;

            ESP_LOGI(TAG, "listening...");
            display_show(DISPLAY_LISTENING, "Listening", "Release to send", &reading);
            beep_n(2);                       // "I'm listening"

            uint8_t *wav = NULL; size_t wav_len = 0;
            size_t frames = audio_record_wav(button_down, &wav, &wav_len);

            if (frames < SAMPLE_RATE_HZ / 4) {  // < ~0.25s = too short
                ESP_LOGW(TAG, "too short, ignored");
                free(wav);
                beep_error();
                display_show(DISPLAY_ERROR, "Too short", "Try again", &reading);
                continue;
            }

            display_show(DISPLAY_THINKING, "Thinking", "Sending audio", &reading);
            tone(1800, 80);                  // "sending"
            // The bridge JSON reply leads with "transcript" then "reply", and
            // "title" is nested last inside "display". A short buffer can be cut
            // off before those fields, so keep generous headroom (see net.c /
            // json_value). Main task stack is raised in sdkconfig.defaults.
            char reply[1024];
            bool ok = net_post_wav(wav, wav_len,
                                   reading.valid ? reading.temperature_c : -999.0f,
                                   reading.valid ? reading.humidity_percent : -999.0f,
                                   reply, sizeof reply);
            free(wav);

            if (ok) {
                ESP_LOGI(TAG, "reply: %s", reply);
                char body[160];
                char title[48];
                json_value(reply, "reply", body, sizeof body);
                json_value(reply, "title", title, sizeof title);
                if (!body[0]) {
                    strncpy(body, reply, sizeof(body) - 1);
                    body[sizeof(body) - 1] = '\0';
                }
                if (!title[0]) snprintf(title, sizeof(title), "Reply");
                display_show(DISPLAY_REPLY, title, body, &reading);
                beep_n(3);                   // "got an answer"
            } else {
                beep_error();
                display_show(DISPLAY_ERROR, "Bridge error", "Check logs", &reading);
            }

            // wait for release so one press = one turn
            while (button_down()) vTaskDelay(pdMS_TO_TICKS(20));
            display_show(DISPLAY_READY, "Ready", "Hold button", &reading);
        }

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
