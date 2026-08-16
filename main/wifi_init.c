#include "wifi_init.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "rtc_guard.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT BIT1

static EventGroupHandle_t wifi_event_group;
static const char *TAG = "wifi_init";

RTC_DATA_ATTR static rtc_wifi_cache_t rtc_wifi_cache;
RTC_DATA_ATTR static uint32_t rtc_wifi_cache_crc;
RTC_DATA_ATTR static uint32_t rtc_wifi_boot_count;

static bool cache_is_valid(void) {
    return rtc_wifi_cache.magic == WIFI_CACHE_MAGIC &&
           rtc_wifi_cache_crc == rtc_guard_crc32(&rtc_wifi_cache, sizeof(rtc_wifi_cache));
}

static void cache_store(uint8_t channel, const uint8_t bssid[6]) {
    rtc_wifi_cache.magic = WIFI_CACHE_MAGIC;
    rtc_wifi_cache.channel = channel;
    memcpy(rtc_wifi_cache.bssid, bssid, 6);
    rtc_wifi_cache_crc = rtc_guard_crc32(&rtc_wifi_cache, sizeof(rtc_wifi_cache));
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi disconnected/failed");
        xEventGroupSetBits(wifi_event_group, WIFI_FAIL_BIT);
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ESP_LOGI(TAG, "Got IP address");
        xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

static void wifi_init_stack(void) {
    wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
}

static bool try_fast_connect(void) {
    ESP_LOGI(TAG, "Attempting fast connect (channel%d)", rtc_wifi_cache.channel);

    wifi_config_t cfg = {0};
    strcpy((char *)cfg.sta.ssid, CONFIG_WIFI_SSID);
    strcpy((char *)cfg.sta.password, CONFIG_WIFI_PASSWORD);
    cfg.sta.channel = rtc_wifi_cache.channel;
    memcpy(cfg.sta.bssid, rtc_wifi_cache.bssid, 6);
    cfg.sta.bssid_set = true;

    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    esp_wifi_connect();

    EventBits_t bits = xEventGroupWaitBits (
        wifi_event_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
        pdTRUE,
        pdFALSE,
        pdMS_TO_TICKS(3000));
    
    return (bits & WIFI_CONNECTED_BIT) != 0;
}

static bool try_full_scan_connect(void) {
    ESP_LOGI(TAG, "Falling back to full scan");

    wifi_config_t cfg = {0};
    strcpy((char *)cfg.sta.ssid, CONFIG_WIFI_SSID);
    strcpy((char *)cfg.sta.password, CONFIG_WIFI_PASSWORD);
    cfg.sta.bssid_set = false;

    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    esp_wifi_connect();

    EventBits_t bits = xEventGroupWaitBits(
        wifi_event_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
        pdTRUE,
        pdFALSE,
        pdMS_TO_TICKS(7000));

    bool connected = (bits & WIFI_CONNECTED_BIT) != 0;

    if (connected) {
        wifi_ap_record_t info;
        esp_err_t err = esp_wifi_sta_get_ap_info(&info);
        if (err == ESP_OK) {
            cache_store(info.primary, info.bssid);
        } else {
            ESP_LOGW(TAG, "esp_wifi_sta_get_ap_info failed: %s", esp_err_to_name(err));
        }
    }
    return connected;
}

bool wifi_connect_fast(void) {
    wifi_init_stack();

    rtc_wifi_boot_count++;
    ESP_LOGI(TAG, "Boot count: %lu", rtc_wifi_boot_count);

    if (cache_is_valid()) {
        if (try_fast_connect()) {
            return true;
        }
        ESP_LOGW(TAG, "Fast connect failed, falling back");
    } else {
        ESP_LOGI(TAG, "No valid WiFi cache, doing full scan");
    }

    return try_full_scan_connect();
}