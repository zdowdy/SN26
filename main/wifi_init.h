#ifndef WIFI_INIT_H
#define WIFI_INIT_H

#include <stdint.h>
#include <stdbool.h>

#define WIFI_CACHE_MAGIC 0xCAFEBABE

typedef struct {
    uint32_t magic;
    uint8_t bssid[6];
    uint8_t channel;
    uint32_t boot_count;
} rtc_wifi_cache_t;

bool wifi_connect_fast(void);

#endif
