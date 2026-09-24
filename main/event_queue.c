#include "event_queue.h"
#include "nvs.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "event_queue";

#define NVS_NAMESPACE "evtq"
#define KEY_HEAD "head"
#define KEY_COUNT "count"

static bool evtq_open(nvs_open_mode_t mode, nvs_handle_t *out_handle) {
    esp_err_t err = nvs_open(NVS_NAMESPACE, mode, out_handle);
    if (err != ESP_OK) {
        // Expected on the very first boot ever, before this namespace has
        // been written to -- callers treat "couldn't open" the same as
        // "nothing queued", which is correct in that case.
        ESP_LOGD(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

// nvs_get_u8 leaves *out_value untouched on ESP_ERR_NVS_NOT_FOUND, so
// pre-seeding it with the fallback and ignoring the return value is safe.
static uint8_t get_u8_or(nvs_handle_t handle, const char *key, uint8_t fallback) {
    uint8_t value = fallback;
    nvs_get_u8(handle, key, &value);
    return value;
}

static void slot_key(uint8_t index, char *out, size_t out_size) {
    snprintf(out, out_size, "evt%u", (unsigned)index);
}

void event_queue_push(uint32_t seq, bool seq_valid, wake_reason_t reason,
                       bool time_valid, int64_t timestamp) {
    nvs_handle_t handle;
    if (!evtq_open(NVS_READWRITE, &handle)) {
        ESP_LOGE(TAG, "Could not open NVS -- event lost: seq=%lu", (unsigned long)seq);
        return;
    }

    uint8_t head = get_u8_or(handle, KEY_HEAD, 0);
    uint8_t count = get_u8_or(handle, KEY_COUNT, 0);

    uint8_t write_index = (uint8_t)((head + count) % EVENT_QUEUE_CAPACITY);
    if (count == EVENT_QUEUE_CAPACITY) {
        // Full: this write lands on the current head slot, so the oldest
        // surviving entry becomes the one right after it.
        head = (uint8_t)((head + 1) % EVENT_QUEUE_CAPACITY);
        ESP_LOGW(TAG, "Event queue full, evicting oldest queued event");
    } else {
        count++;
    }

    queued_event_t entry = {
        .seq = seq,
        .seq_valid = seq_valid,
        .reason = reason,
        .time_valid = time_valid,
        .timestamp = timestamp,
    };

    char key[8];
    slot_key(write_index, key, sizeof(key));
    nvs_set_blob(handle, key, &entry, sizeof(entry));
    nvs_set_u8(handle, KEY_HEAD, head);
    nvs_set_u8(handle, KEY_COUNT, count);
    nvs_commit(handle);
    nvs_close(handle);

    ESP_LOGI(TAG, "Queued event seq=%lu at slot %u (count now %u)",
             (unsigned long)seq, (unsigned)write_index, (unsigned)count);
}

uint8_t event_queue_count(void) {
    nvs_handle_t handle;
    if (!evtq_open(NVS_READONLY, &handle)) {
        return 0;
    }
    uint8_t count = get_u8_or(handle, KEY_COUNT, 0);
    nvs_close(handle);
    return count;
}

uint8_t event_queue_peek_all(queued_event_t *out_events, uint8_t max_out) {
    nvs_handle_t handle;
    if (!evtq_open(NVS_READONLY, &handle)) {
        return 0;
    }

    uint8_t head = get_u8_or(handle, KEY_HEAD, 0);
    uint8_t count = get_u8_or(handle, KEY_COUNT, 0);
    uint8_t n = count < max_out ? count : max_out;

    for (uint8_t i = 0; i < n; i++) {
        uint8_t index = (uint8_t)((head + i) % EVENT_QUEUE_CAPACITY);
        char key[8];
        slot_key(index, key, sizeof(key));
        size_t out_len = sizeof(out_events[i]);
        esp_err_t err = nvs_get_blob(handle, key, &out_events[i], &out_len);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to read queued slot %u: %s -- returning %u of %u",
                      (unsigned)index, esp_err_to_name(err), (unsigned)i, (unsigned)count);
            n = i;
            break;
        }
    }

    nvs_close(handle);
    return n;
}

bool event_queue_max_valid_seq(uint32_t *out_seq) {
    queued_event_t events[EVENT_QUEUE_CAPACITY];
    uint8_t n = event_queue_peek_all(events, EVENT_QUEUE_CAPACITY);

    bool found = false;
    uint32_t max_seq = 0;
    for (uint8_t i = 0; i < n; i++) {
        // A seq_valid=false entry carries a placeholder seq (0), not a real
        // number the backend will dedup against -- it can't collide, so it
        // doesn't constrain the resume point.
        if (events[i].seq_valid && (!found || events[i].seq > max_seq)) {
            max_seq = events[i].seq;
            found = true;
        }
    }

    if (found) {
        *out_seq = max_seq;
    }
    return found;
}

void event_queue_clear(void) {
    nvs_handle_t handle;
    if (!evtq_open(NVS_READWRITE, &handle)) {
        return;
    }
    nvs_set_u8(handle, KEY_HEAD, 0);
    nvs_set_u8(handle, KEY_COUNT, 0);
    nvs_commit(handle);
    nvs_close(handle);
    // The "evtN" slot blobs themselves are left in place -- they'll just be
    // overwritten by future pushes. Erasing them now would only spend
    // extra write cycles for no behavioral difference, since count=0
    // already makes them unreachable.
}
