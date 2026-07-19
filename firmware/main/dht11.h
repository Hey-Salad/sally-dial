#pragma once
#include <stdbool.h>

typedef struct {
    float temperature_c;
    float humidity_percent;
    bool valid;
} dht11_reading_t;

void dht11_init(void);
dht11_reading_t dht11_read(void);
