// Mic capture: ESP-IDF I2S PDM RX -> int16 PCM -> WAV, for Sally Dial.
#include "audio.h"
#include "board.h"
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2s_pdm.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "audio";
static i2s_chan_handle_t s_rx_chan;

#define READ_CHUNK_SAMPLES 512

void audio_init(void)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 6;
    chan_cfg.dma_frame_num = READ_CHUNK_SAMPLES;
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, NULL, &s_rx_chan));

    i2s_pdm_rx_config_t pdm_cfg = {
        .clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(SAMPLE_RATE_HZ),
        .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .clk = PDM_CLK_GPIO,   // resolves through PDM_SWAP_CLK_DATA in board.h
            .din = PDM_DIN_GPIO,
            .invert_flags = {
                .clk_inv = false,
            },
        },
    };
    ESP_ERROR_CHECK(i2s_channel_init_pdm_rx_mode(s_rx_chan, &pdm_cfg));
    ESP_LOGI(TAG, "PDM RX ready: %d Hz, clk GPIO%d, data GPIO%d (swap=%d)",
             SAMPLE_RATE_HZ, PDM_CLK_GPIO, PDM_DIN_GPIO, PDM_SWAP_CLK_DATA);
}

static void put_le32(uint8_t *p, uint32_t v) { p[0]=v; p[1]=v>>8; p[2]=v>>16; p[3]=v>>24; }
static void put_le16(uint8_t *p, uint16_t v) { p[0]=v; p[1]=v>>8; }

static void write_wav_header(uint8_t *h, uint32_t data_bytes)
{
    memcpy(h, "RIFF", 4);
    put_le32(h+4, 36 + data_bytes);
    memcpy(h+8, "WAVE", 4);
    memcpy(h+12, "fmt ", 4);
    put_le32(h+16, 16);              // fmt chunk size
    put_le16(h+20, 1);               // PCM
    put_le16(h+22, 1);               // mono
    put_le32(h+24, SAMPLE_RATE_HZ);
    put_le32(h+28, SAMPLE_RATE_HZ * 2); // byte rate (mono, 16-bit)
    put_le16(h+32, 2);               // block align
    put_le16(h+34, 16);              // bits per sample
    memcpy(h+36, "data", 4);
    put_le32(h+40, data_bytes);
}

size_t audio_record_wav(bool (*keep_going)(void), uint8_t **out, size_t *out_len)
{
    const size_t max_frames = (size_t)SAMPLE_RATE_HZ * MAX_RECORD_SEC;
    const size_t cap_bytes = 44 + max_frames * 2;

    uint8_t *wav = heap_caps_malloc(cap_bytes, MALLOC_CAP_SPIRAM);
    if (!wav) wav = heap_caps_malloc(cap_bytes, MALLOC_CAP_DEFAULT);
    if (!wav) { ESP_LOGE(TAG, "no memory for %u bytes", (unsigned)cap_bytes); return 0; }

    int16_t *pcm = (int16_t *)(wav + 44);
    size_t frames = 0;

    ESP_ERROR_CHECK(i2s_channel_enable(s_rx_chan));

    int16_t buf[READ_CHUNK_SAMPLES];
    while (keep_going() && frames < max_frames) {
        size_t got = 0;
        esp_err_t r = i2s_channel_read(s_rx_chan, buf, sizeof buf, &got, pdMS_TO_TICKS(100));
        if (r != ESP_OK) continue;
        size_t samples = got / sizeof(buf[0]);
        for (size_t i = 0; i < samples && frames < max_frames; i++) {
            pcm[frames++] = buf[i];
        }
    }

    i2s_channel_disable(s_rx_chan);

    uint32_t data_bytes = frames * 2;
    write_wav_header(wav, data_bytes);
    *out = wav;
    *out_len = 44 + data_bytes;
    ESP_LOGI(TAG, "captured %u frames (%.1fs, %u bytes)",
             (unsigned)frames, frames / (float)SAMPLE_RATE_HZ, (unsigned)*out_len);
    return frames;
}
