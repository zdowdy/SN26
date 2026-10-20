#ifndef WIFI_INIT_H
#define WIFI_INIT_H

#include <stdint.h>
#include <stdbool.h>

#define WIFI_CACHE_MAGIC 0xCAFEBABE

// boot_count is intentionally not in here -- it changes every boot
// regardless of cache validity, so bundling it in would make the CRC
// go stale immediately and never match again.
typedef struct {
    uint32_t magic;
    uint8_t bssid[6];
    uint8_t channel;
} rtc_wifi_cache_t;

bool wifi_connect_fast(void);

// Tell wifi_init that Wi-Fi was up but the backend couldn't be reached, so it
// can work out whether the static IP config is to blame.
void wifi_report_backend_unreachable(void);

#endif
