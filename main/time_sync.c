#include "time_sync.h"
#include "esp_netif_sntp.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "rtc_guard.h"
#include <time.h>
#include <sys/time.h>

static const char *TAG = "time_sync";

// Every wake now grounds the system clock from the DS3231 hardware RTC
// (see main.c's time_sync_adopt_external_time() call), not the internal
// RTC slow clock -- so this interval only needs to bound the DS3231's own
// drift (~2ppm, roughly 1-2 minutes/year), not the internal oscillator's
// ~1% drift that originally justified 45 minutes. At ~2ppm, accumulating
// this system's ~30s tolerance takes on the order of 6 months; a week
// keeps a large margin under that while still regularly confirming the
// network path and the DS3231 itself are still working.
#define RESYNC_INTERVAL_SEC (7 * 24 * 60 * 60)

typedef struct {
    bool synced;
    int64_t last_sync_time;
} time_state_t;

RTC_DATA_ATTR static time_state_t s_state = { .synced = false, .last_sync_time = 0 };
RTC_DATA_ATTR static uint32_t s_state_crc = 0;

static void update_crc(void) {
    s_state_crc = rtc_guard_crc32(&s_state, sizeof(s_state));
}

bool time_sync_perform(void) {
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&config);

    esp_err_t err = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(5000));
    esp_netif_sntp_deinit();

    if (err == ESP_OK) {
        s_state.synced = true;
        s_state.last_sync_time = time(NULL);
        update_crc();

        time_t now = time(NULL);
        struct tm tm_utc;
        gmtime_r(&now, &tm_utc);
        char buf[32];
        strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
        ESP_LOGI(TAG, "SNTP synced, device UTC time now: %s", buf);
    } else {
        // Leave stored state untouched -- a failed periodic resync shouldn't
        // discard a still-recent, previously-successful sync. If there was
        // no valid prior sync (fresh boot), it correctly stays invalid.
        ESP_LOGW(TAG, "SNTP sync failed: %s", esp_err_to_name(err));
    }
    return s_state.synced;
}

void time_sync_adopt_external_time(const struct tm *authoritative_time) {
    struct tm tm_copy = *authoritative_time;
    time_t epoch = mktime(&tm_copy);

    struct timeval tv = { .tv_sec = epoch, .tv_usec = 0 };
    settimeofday(&tv, NULL);

    // Deliberately does not touch last_sync_time -- this isn't an SNTP
    // round-trip, so it must not reset time_sync_resync_due()'s clock.
    s_state.synced = true;
    update_crc();

    ESP_LOGI(TAG, "System time adopted from external RTC");
}

bool time_sync_is_valid(void) {
    if (s_state_crc != rtc_guard_crc32(&s_state, sizeof(s_state))) {
        return false;
    }
    return s_state.synced;
}

bool time_sync_resync_due(void) {
    if (!time_sync_is_valid()) {
        return true;
    }
    return (time(NULL) - s_state.last_sync_time) >= RESYNC_INTERVAL_SEC;
}

int64_t time_sync_get_unix_time(void) {
    return (int64_t)time(NULL);
}
