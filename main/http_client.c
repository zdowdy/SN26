#include "http_client.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "signing.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LAST_SEQ_MAX_ATTEMPTS 3
#define LAST_SEQ_RETRY_DELAY_MS 500

// Sized for EVENT_QUEUE_CAPACITY events at up to ~150 bytes each (worst
// case: a full 32-bit seq, "motion_and_door", and a 64-bit timestamp),
// plus the batch wrapper -- with generous headroom.
#define BATCH_JSON_BUF_SIZE 2048

static const char *TAG = "http_client";

static const char *sensor_type_string(wake_reason_t reason) {
    switch (reason) {
        case WAKE_REASON_PIR:
            return "motion";
        case WAKE_REASON_REED:
            return "door_open";
        case WAKE_REASON_BOTH:
            return "motion_and_door";
        case WAKE_REASON_BOOT:
            return "boot";
        case WAKE_REASON_UNKNOWN:
        default:
            return "unknown";
    }
}

// Appends formatted text at `offset`, clamping the returned offset to
// buf_size so a later call can never underflow buf_size - offset even if
// this write was truncated.
static size_t append_json(char *buf, size_t buf_size, size_t offset, const char *fmt, ...) {
    if (offset >= buf_size) {
        return offset;
    }
    va_list args;
    va_start(args, fmt);
    int written = vsnprintf(buf + offset, buf_size - offset, fmt, args);
    va_end(args);
    if (written < 0) {
        return offset;
    }
    size_t new_offset = offset + (size_t)written;
    return new_offset < buf_size ? new_offset : buf_size;
}

static void build_batch_json_payload(const char *device_id, const queued_event_t *events,
                                      uint8_t count, uint8_t backlog_depth,
                                      char *out_buf, size_t buf_size) {
    size_t offset = 0;
    offset = append_json(out_buf, buf_size, offset,
                          "{\"backlog_depth\": %u, \"events\": [", (unsigned)backlog_depth);

    for (uint8_t i = 0; i < count; i++) {
        const queued_event_t *e = &events[i];
        offset = append_json(out_buf, buf_size, offset,
                              "%s{\"device_id\": \"%s\", \"seq\": %lu, \"seq_valid\": %s, "
                              "\"sensor_type\": \"%s\", \"timestamp\": ",
                              i == 0 ? "" : ", ", device_id, (unsigned long)e->seq,
                              e->seq_valid ? "true" : "false", sensor_type_string(e->reason));
        offset = e->time_valid
                     ? append_json(out_buf, buf_size, offset, "%lld}", (long long)e->timestamp)
                     : append_json(out_buf, buf_size, offset, "null}");
    }

    append_json(out_buf, buf_size, offset, "]}");
}

esp_err_t http_post_events_batch(const char *device_id, const queued_event_t *events,
                                  uint8_t count, uint8_t backlog_depth) {
    if (count == 0) {
        return ESP_OK;
    }

    char *json_buf = malloc(BATCH_JSON_BUF_SIZE);
    if (json_buf == NULL) {
        ESP_LOGE(TAG, "Failed to allocate %d-byte batch JSON buffer", BATCH_JSON_BUF_SIZE);
        return ESP_ERR_NO_MEM;
    }
    build_batch_json_payload(device_id, events, count, backlog_depth, json_buf, BATCH_JSON_BUF_SIZE);

    // Sign the exact bytes that will be sent: the same buffer and the same
    // length that set_post_field() gets below, never a rebuilt copy.
    char signature[SIGNATURE_HEX_LEN + 1];
    if (!signing_hmac_hex((const uint8_t *)json_buf, strlen(json_buf), signature)) {
        ESP_LOGE(TAG, "Could not sign batch; not sending it unsigned");
        free(json_buf);
        return ESP_FAIL;
    }

    esp_http_client_config_t config = {
        .url = CONFIG_BACKEND_BASE_URL "/events/batch",
        .method = HTTP_METHOD_POST,
        .timeout_ms = 8000, // a full batch can take longer than one event
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "X-Signature", signature);
    esp_http_client_set_post_field(client, json_buf, strlen(json_buf));

    esp_err_t err = esp_http_client_perform(client);
    int status = -1;
    if (err == ESP_OK) {
        status = esp_http_client_get_status_code(client);
        ESP_LOGI(TAG, "POST /events/batch completed, status = %d, count = %u", status, (unsigned)count);
    } else {
        ESP_LOGW(TAG, "POST /events/batch failed: %s", esp_err_to_name(err));
    }

    esp_http_client_cleanup(client);
    free(json_buf);

    if (err != ESP_OK) {
        return err;
    }
    return (status >= 200 && status < 300) ? ESP_OK : ESP_FAIL;
}

static bool http_get_last_seq_once(const char *device_id, int32_t *out_seq) {
    char url[160];
    snprintf(url, sizeof(url), "%s/devices/%s/last_seq", CONFIG_BACKEND_BASE_URL, device_id);

    esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = 5000,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "GET last_seq failed to open: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return false;
    }

    esp_http_client_fetch_headers(client);

    char body[16] = {0};
    int read_len = esp_http_client_read(client, body, sizeof(body) - 1);

    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    if (read_len <= 0) {
        ESP_LOGW(TAG, "GET last_seq: empty or failed response");
        return false;
    }

    body[read_len] = '\0';
    *out_seq = (int32_t)strtol(body, NULL, 10);
    return true;
}

bool http_get_last_seq(const char *device_id, int32_t *out_seq) {
    for (int attempt = 1; attempt <= LAST_SEQ_MAX_ATTEMPTS; attempt++) {
        if (http_get_last_seq_once(device_id, out_seq)) {
            return true;
        }
        if (attempt < LAST_SEQ_MAX_ATTEMPTS) {
            ESP_LOGW(TAG, "Retrying last_seq lookup (attempt %d/%d)", attempt + 1, LAST_SEQ_MAX_ATTEMPTS);
            vTaskDelay(pdMS_TO_TICKS(LAST_SEQ_RETRY_DELAY_MS));
        }
    }
    return false;
}
