#include "time_sync.h"
#include "esp_netif_sntp.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "rtc_guard.h"
#include <time.h>

static const char *TAG = "time_sync";

RTC_DATA_ATTR static bool s_time_synced = false;
RTC_DATA_ATTR static uint32_t s_time_synced_crc = 0;

static void update_crc(void) {
    s_time_synced_crc = rtc_guard_crc32(&s_time_synced, sizeof(s_time_synced));
}

bool time_sync_perform(void) {
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&config);

    esp_err_t err = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(5000));
    esp_netif_sntp_deinit();

    s_time_synced = (err == ESP_OK);
    update_crc();
    if (!s_time_synced) {
        ESP_LOGW(TAG, "SNTP sync failed: %s", esp_err_to_name(err));
    }
    return s_time_synced;
}

bool time_sync_is_valid(void) {
    if (s_time_synced_crc != rtc_guard_crc32(&s_time_synced, sizeof(s_time_synced))) {
        return false;
    }
    return s_time_synced;
}

int64_t time_sync_get_unix_time(void) {
    return (int64_t)time(NULL);
}
