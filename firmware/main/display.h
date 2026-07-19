#pragma once
#include "dht11.h"

typedef enum {
    DISPLAY_BOOTING,
    DISPLAY_WIFI_CONNECTING,
    DISPLAY_READY,
    DISPLAY_LISTENING,
    DISPLAY_THINKING,
    DISPLAY_REPLY,
    DISPLAY_ERROR,
} display_mode_t;

void display_init(void);
void display_show(display_mode_t mode, const char *title, const char *body, const dht11_reading_t *reading);
