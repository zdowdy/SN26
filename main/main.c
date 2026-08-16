#include "power_mgmt.h"
#include "nvs_flash.h"
#include "wifi_init.h"
#include "http_client.h"
#include "device_id.h"
#include "event_seq.h"
#include "time_sync.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdbool.h>
#include <stdint.h>

static const char *TAG = "app_main";

void app_main(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    power_mgmt_configure_wake_sources();
    wake_reason_t reason = power_mgmt_get_wake_reason();
    power_mgmt_print_wake_reason();

    char device_id[DEVICE_ID_STRLEN + 1];
    device_id_get(device_id, sizeof(device_id));
    ESP_LOGI(TAG, "Device ID: %s", device_id);

    bool connected = wifi_connect_fast();
    ESP_LOGI(TAG, "WIFI connect result: %d", connected);

    if (connected) {
        uint32_t seq;
        bool seq_valid = true;

        // Resume from the backend whenever local state can't be trusted -- either
        // RTC memory was just wiped by a power cycle, or (rarer) it silently
        // corrupted during retention and the CRC no longer matches.
        bool need_seq_resume = (reason == WAKE_REASON_BOOT) || !event_seq_is_valid();

        if (need_seq_resume) {
            int32_t last_seq;
            if (http_get_last_seq(device_id, &last_seq)) {
                seq = event_seq_resume((uint32_t)(last_seq + 1));
                ESP_LOGI(TAG, "Resuming seq at %lu", (unsigned long)seq);
            } else {
                // No trustworthy resume point after retries -- send the event anyway
                // (a dropped alert is worse than a mislabeled one), but flag seq so the
                // backend doesn't let this placeholder clobber its real dedup state.
                seq = event_seq_resume(0);
                seq_valid = false;
                ESP_LOGW(TAG, "last_seq lookup failed after retries; seq marked unreliable");
            }
        } else {
            seq = event_seq_next();
        }

        // Time sync only happens on a fresh boot -- a normal sleep-wake trusts
        // whatever time_sync_perform() last set, since the clock keeps correct
        // time across deep sleep on its own (unlike RTC_DATA_ATTR, this isn't
        // retention memory that a CRC check needs to cover).
        if (reason == WAKE_REASON_BOOT && !time_sync_perform()) {
            ESP_LOGW(TAG, "Time sync failed; events this boot will report timestamp: null");
        }

        http_post_event(reason, device_id, seq, seq_valid, time_sync_is_valid(), time_sync_get_unix_time());
    }

    esp_err_t disc_err = esp_wifi_disconnect();
    if (disc_err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_disconnect() returned %s", esp_err_to_name(disc_err));
    }

    esp_err_t stop_err = esp_wifi_stop();
    if (stop_err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_stop() returned %s", esp_err_to_name(stop_err));
    }

    power_mgmt_wait_for_wake_pins_clear();

    esp_deep_sleep_start();
}
