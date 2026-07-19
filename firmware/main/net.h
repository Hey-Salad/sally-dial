#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Connects to WiFi (blocks until got-IP or times out). Returns true on success.
bool wifi_start(void);

// POSTs the WAV to the bridge as audio/wav plus sensor/device headers. On HTTP 200, copies up to
// reply_sz-1 bytes of the JSON response body into `reply`. Returns true on 200.
bool net_post_wav(const uint8_t *wav, size_t len, float temperature_c, float humidity_percent, char *reply, size_t reply_sz);
