#include "time_sync.h"
#include "esp_netif_sntp.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "rtc_guard.h"
#include <time.h>

static const char *TAG = "time_sync";

// Deep sleep keeps time using the RTC slow clock, which on this board falls
// back to an uncalibrated internal oscillator -- field-measured at ~1%
// drift (12s over an 18-minute gap). 45 minutes keeps worst-case error
// under the ~30s this system can tolerate for correlating events.
#define RESYNC_INTERVAL_SEC (45 * 60)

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
