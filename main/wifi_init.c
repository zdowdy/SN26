#include "wifi_init.h"
#include "esp_wifi.h"
#include "esp_netif.h"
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

#ifdef CONFIG_STATIC_IP_ENABLE
// Replaces the DHCP exchange with fixed addressing. Must run after the netif
// exists and before esp_wifi_connect(), so the DHCP client never gets a
// chance to run.
//
// Values come from CONFIG_STATIC_IP_ADDR / _NETMASK / _GATEWAY / _DNS
// (strings, e.g. "192.168.1.6").
//
// Errors are logged and the function returns early rather than aborting, so a
// bad config doesn't reboot-loop the node.
static void apply_static_ip(esp_netif_t *netif) {
    // The DHCP client was attached by esp_netif_create_default_wifi_sta().
    // Setting an address by hand while it's still running is refused, so it
    // has to be stopped first. "Already stopped" is fine -- that's the state
    // we want.
    esp_err_t err = esp_netif_dhcpc_stop(netif);
    if (err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
        ESP_LOGE(TAG, "Failed to stop DHCP client: %s", esp_err_to_name(err));
        return;
    }

    // esp_netif_str_to_ip4 writes the parsed address into the variable we
    // point it at, so each call targets one field of the struct.
    esp_netif_ip_info_t ip_info = {0};
    if (esp_netif_str_to_ip4(CONFIG_STATIC_IP_ADDR, &ip_info.ip) != ESP_OK ||
        esp_netif_str_to_ip4(CONFIG_STATIC_IP_NETMASK, &ip_info.netmask) != ESP_OK ||
        esp_netif_str_to_ip4(CONFIG_STATIC_IP_GATEWAY, &ip_info.gw) != ESP_OK) {
        ESP_LOGE(TAG, "Static IP config has an invalid address string");
        return;
    }

    err = esp_netif_set_ip_info(netif, &ip_info);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set static IP info: %s", esp_err_to_name(err));
        return;
    }

    // DNS is a separate struct: its address field can hold IPv4 or IPv6, so
    // the type has to be set too or the stack won't know which was filled in.
    esp_netif_dns_info_t dns = {0};
    if (esp_netif_str_to_ip4(CONFIG_STATIC_IP_DNS, &dns.ip.u_addr.ip4) != ESP_OK) {
        ESP_LOGE(TAG, "Static IP config has an invalid DNS string");
        return;
    }
    dns.ip.type = ESP_IPADDR_TYPE_V4;

    err = esp_netif_set_dns_info(netif, ESP_NETIF_DNS_MAIN, &dns);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set DNS server: %s", esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "Static IP configured: %s", CONFIG_STATIC_IP_ADDR);
}
#endif

static void wifi_init_stack(void) {
    wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();
#ifdef CONFIG_STATIC_IP_ENABLE
    apply_static_ip(sta_netif);
#endif
    (void)sta_netif;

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