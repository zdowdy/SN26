#include "http_client.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "http_client";

static const char *sensor_type_string(wake_reason_t reason) {
    switch (reason) {
        case WAKE_REASON_PIR:
            return "motion";
        case WAKE_REASON_REED:
            return "door_open";
        case WAKE_REASON_BOTH:
            return "motion_and_door";
        case WAKE_REASON_UNKNOWN:
        default:
            return "unknown";
    }
}

static void build_json_payload(wake_reason_t reason, char *out_buf, size_t buf_size) {
    const char *type_str = sensor_type_string(reason);
    snprintf(out_buf, buf_size, "{\"sensor_type\": \"%s\"}", type_str);
}

esp_err_t http_post_event(wake_reason_t reason) {
    char json_buf[64];
    build_json_payload(reason, json_buf, sizeof(json_buf));

    esp_http_client_config_t config = {
        .url = CONFIG_BACKEND_URL,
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