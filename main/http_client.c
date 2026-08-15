#include "http_client.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define LAST_SEQ_MAX_ATTEMPTS 3
#define LAST_SEQ_RETRY_DELAY_MS 500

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

static void build_json_payload(wake_reason_t reason, const char *device_id, uint32_t seq,
                                bool seq_valid, bool time_valid, int64_t timestamp,
                                char *out_buf, size_t buf_size) {
    const char *type_str = sensor_type_string(reason);
    const char *seq_valid_str = seq_valid ? "true" : "false";

    if (time_valid) {
        snprintf(out_buf, buf_size,
                 "{\"device_id\": \"%s\", \"seq\": %lu, \"seq_valid\": %s, \"sensor_type\": \"%s\", \"timestamp\": %lld}",
                 device_id, (unsigned long)seq, seq_valid_str, type_str, (long long)timestamp);
    } else {
        snprintf(out_buf, buf_size,
                 "{\"device_id\": \"%s\", \"seq\": %lu, \"seq_valid\": %s, \"sensor_type\": \"%s\", \"timestamp\": null}",
                 device_id, (unsigned long)seq, seq_valid_str, type_str);
    }
}

esp_err_t http_post_event(wake_reason_t reason, const char *device_id, uint32_t seq,
                           bool seq_valid, bool time_valid, int64_t timestamp) {
    char json_buf[192];
    build_json_payload(reason, device_id, seq, seq_valid, time_valid, timestamp, json_buf, sizeof(json_buf));

    esp_http_client_config_t config = {
        .url = CONFIG_BACKEND_BASE_URL "/event",
        .method = HTTP_METHOD_POST,
        .timeout_ms = 5000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);

    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, json_buf, strlen(json_buf));

    esp_err_t err = esp_http_client_perform(client);

    if (err == ESP_OK) {
        int status = esp_http_client_get_status_code(client);
        ESP_LOGI(TAG, "POST /event completed, status = %d", status);
    } else {
        ESP_LOGW(TAG, "POST /event failed: %s", esp_err_to_name(err));
    }

    esp_http_client_cleanup(client);
    return err;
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
