#include "power_mgmt.h"
#include "nvs_flash.h"
#include "wifi_init.h"
#include "http_client.h"
#include "device_id.h"
#include "event_seq.h"
#include "event_queue.h"
#include "time_sync.h"
#include "i2c_bus.h"
#include "DS3231.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

static const char *TAG = "app_main";

// Writes the just-corrected system clock back into the DS3231 so its own
// (tiny, but real) drift gets periodically re-anchored against true SNTP
// ground truth. Only called after a successful time_sync_perform() -- there
// is nothing freshly-correct to write back otherwise.
static void sync_ds3231_from_system_clock(i2c_master_dev_handle_t ds3231_handle) {
    if (ds3231_handle == NULL) {
        return;
    }

    time_t now = time(NULL);
    struct tm utc_tm;
    gmtime_r(&now, &utc_tm);

    esp_err_t err = ds3231_set_time(ds3231_handle, &utc_tm);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to write corrected time back to DS3231: %s", esp_err_to_name(err));
    }
}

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

    // Ground this wake's system clock from the DS3231 before anything else
    // reads it -- unlike RTC_DATA_ATTR state, the DS3231 survives a full
    // power cycle, and it drifts far less than the internal RTC between
    // wakes. Skipped on RECHECK wakes since those never push an event and
    // have nothing that needs an accurate timestamp.
    i2c_master_bus_handle_t bus_handle = NULL;
    i2c_master_dev_handle_t ds3231_handle = NULL;

    if (reason != WAKE_REASON_RECHECK) {
        struct tm rtc_time;
        if (i2c_bus_init(&bus_handle) == ESP_OK &&
            ds3231_init(bus_handle, &ds3231_handle) == ESP_OK &&
            ds3231_get_time(ds3231_handle, &rtc_time) == ESP_OK) {
            time_sync_adopt_external_time(&rtc_time);
        } else {
            ESP_LOGW(TAG, "Could not read DS3231; system time not corrected this wake");
        }
    }

    // Resume from the backend whenever local state can't be trusted -- RTC
    // memory was just wiped by a power cycle, it silently corrupted during
    // retention (CRC mismatch), or an earlier resume failed and the counter
    // is only a placeholder that would collide with seqs already stored.
    bool need_seq_resume = (reason == WAKE_REASON_BOOT) || !event_seq_is_trusted();

    if (reason != WAKE_REASON_RECHECK && !need_seq_resume) {
        // Common path: local seq state is trustworthy, so this wake's event
        // can be made durable right now, before the radio -- the one part
        // of this cycle that can actually fail -- ever comes up. Whatever
        // time state is already cached from a past sync is good enough;
        // this event doesn't wait on a fresh SNTP round-trip.
        uint32_t seq = event_seq_next();
        bool time_valid = time_sync_is_valid();
        int64_t timestamp = time_valid ? time_sync_get_unix_time() : 0;
        event_queue_push(seq, /*seq_valid=*/true, reason, time_valid, timestamp);
    }

    bool connected = false;
    if (reason != WAKE_REASON_RECHECK) {
        connected = wifi_connect_fast();
        ESP_LOGI(TAG, "WIFI connect result: %d", connected);
    } else {
        ESP_LOGI(TAG, "Recheck wake -- skipping WiFi, just re-checking wake pins");
    }

    if (connected) {
        if (need_seq_resume) {
            // Rare path: local seq state can't be trusted, so -- unlike the
            // common path above -- this event can't be made durable until
            // the backend tells us where to resume. There's no way around
            // needing the radio up first for this one case.
            int32_t last_seq;
            uint32_t seq;
            bool seq_valid = true;
            if (http_get_last_seq(device_id, &last_seq)) {
                // The backend only knows seqs it has *received*. Events queued
                // before a power loss already own seqs it has never seen --
                // resuming from last_seq alone would reuse one, and the
                // backend's dedup would silently discard whichever event
                // arrived second. Resume past both.
                int64_t resume_from = (int64_t)last_seq + 1;
                uint32_t max_queued;
                if (event_queue_max_valid_seq(&max_queued) &&
                    (int64_t)max_queued + 1 > resume_from) {
                    ESP_LOGI(TAG, "Queue holds undelivered seq %lu (backend last_seq=%ld); resuming past it",
                             (unsigned long)max_queued, (long)last_seq);
                    resume_from = (int64_t)max_queued + 1;
                }
                seq = event_seq_resume((uint32_t)resume_from);
                ESP_LOGI(TAG, "Resuming seq at %lu", (unsigned long)seq);
            } else {
                // No trustworthy resume point after retries -- send the event anyway
                // (a dropped alert is worse than a mislabeled one), but flag seq so the
                // backend doesn't let this placeholder clobber its real dedup state.
                // Marking it untrusted makes the next wake retry the resume
                // rather than counting up from 0 into seqs the backend already has.
                seq = event_seq_mark_untrusted();
                seq_valid = false;
                ESP_LOGW(TAG, "last_seq lookup failed after retries; seq marked unreliable");
            }

            if (!time_sync_perform()) {
                ESP_LOGW(TAG, "Time sync failed; this event will report timestamp: null");
            } else {
                sync_ds3231_from_system_clock(ds3231_handle);
            }
            bool time_valid = time_sync_is_valid();
            event_queue_push(seq, seq_valid, reason, time_valid,
                              time_valid ? time_sync_get_unix_time() : 0);
        } else if (time_sync_resync_due()) {
            // The RTC keeps *a* clock running across deep sleep, but not an
            // accurate one, so drift needs periodic correction. This only
            // benefits events from here on -- it doesn't retroactively fix
            // the timestamp already recorded for this wake's event above.
            if (!time_sync_perform()) {
                ESP_LOGW(TAG, "Time sync resync failed; future events may report timestamp: null");
            } else {
                sync_ds3231_from_system_clock(ds3231_handle);
            }
        }

        uint8_t backlog_depth = event_queue_count();
        queued_event_t pending[EVENT_QUEUE_CAPACITY];
        uint8_t pending_count = event_queue_peek_all(pending, EVENT_QUEUE_CAPACITY);

        if (pending_count > 0) {
            esp_err_t post_err = http_post_events_batch(device_id, pending, pending_count, backlog_depth);
            if (post_err == ESP_OK) {
                event_queue_clear();
                ESP_LOGI(TAG, "Delivered and cleared %u queued event(s)", (unsigned)pending_count);
            } else {
                ESP_LOGW(TAG, "Batch delivery failed; keeping %u event(s) queued for next wake",
                         (unsigned)pending_count);
                wifi_report_backend_unreachable();
            }
        }
    } else if (need_seq_resume && reason != WAKE_REASON_RECHECK) {
        // Can't ask the backend where to resume, but dropping the event
        // would leave no record of it anywhere. Same rule as a failed
        // resume: queue it now under a placeholder seq flagged invalid, so
        // it can't collide with a real one. trusted stays 0, so the next
        // wake with WiFi retries the resume.
        uint32_t seq = event_seq_mark_untrusted();
        bool time_valid = time_sync_is_valid();
        int64_t timestamp = time_valid ? time_sync_get_unix_time() : 0;
        event_queue_push(seq, /*seq_valid=*/false, reason, time_valid, timestamp);
        ESP_LOGW(TAG, "WiFi unavailable and seq needs backend resume -- queued event under placeholder seq");
    }

    if (reason != WAKE_REASON_RECHECK) {
        esp_err_t disc_err = esp_wifi_disconnect();
        if (disc_err != ESP_OK) {
            ESP_LOGW(TAG, "esp_wifi_disconnect() returned %s", esp_err_to_name(disc_err));
        }

        esp_err_t stop_err = esp_wifi_stop();
        if (stop_err != ESP_OK) {
            ESP_LOGW(TAG, "esp_wifi_stop() returned %s", esp_err_to_name(stop_err));
        }
    }

    power_mgmt_wait_for_wake_pins_clear();

    esp_deep_sleep_start();
}
