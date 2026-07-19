#include "dht11.h"
#include "board.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "rom/ets_sys.h"

static const char *TAG = "dht11";

void dht11_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << PIN_DHT11,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&cfg);
}

static bool wait_level(int level, int timeout_us)
{
    int64_t start = esp_timer_get_time();
    while (gpio_get_level(PIN_DHT11) != level) {
        if (esp_timer_get_time() - start > timeout_us) return false;
        ets_delay_us(1);
    }
    return true;
}

dht11_reading_t dht11_read(void)
{
    uint8_t data[5] = {0};
    dht11_reading_t reading = { .valid = false };

    gpio_set_direction(PIN_DHT11, GPIO_MODE_OUTPUT_OD);
    gpio_set_level(PIN_DHT11, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_DHT11, 1);
    ets_delay_us(30);
    gpio_set_direction(PIN_DHT11, GPIO_MODE_INPUT);

    if (!wait_level(0, 100) || !wait_level(1, 100) || !wait_level(0, 100)) {
        ESP_LOGW(TAG, "no DHT11 response");
        return reading;
    }

    for (int bit = 0; bit < 40; bit++) {
        if (!wait_level(1, 80)) return reading;
        int64_t high_start = esp_timer_get_time();
        if (!wait_level(0, 100)) return reading;
        int high_us = (int)(esp_timer_get_time() - high_start);
        data[bit / 8] <<= 1;
        if (high_us > 45) data[bit / 8] |= 1;
    }

    uint8_t sum = data[0] + data[1] + data[2] + data[3];
    if (sum != data[4]) {
        ESP_LOGW(TAG, "checksum mismatch %02x != %02x", sum, data[4]);
        return reading;
    }

    reading.humidity_percent = data[0] + data[1] / 10.0f;
    reading.temperature_c = data[2] + data[3] / 10.0f;
    reading.valid = true;
    ESP_LOGI(TAG, "temperature %.1f C, humidity %.1f %%", reading.temperature_c, reading.humidity_percent);
    return reading;
}
