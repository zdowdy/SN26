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

// CONFIG_WIFI_SSID / _PASSWORD are string literals, so sizeof() is known at
// compile time and an oversized value fails the build instead of overflowing
// the fixed-size fields in wifi_config_t at runtime.
// The SSID field holds up to 32 bytes with no terminator required; the
// password field holds up to 63 characters plus the terminator.
#define STA_SSID_FIELD_SIZE sizeof(((wifi_config_t *)0)->sta.ssid)
#define STA_PASSWORD_FIELD_SIZE sizeof(((wifi_config_t *)0)->sta.password)
_Static_assert(sizeof(CONFIG_WIFI_SSID) - 1 <= STA_SSID_FIELD_SIZE,
               "CONFIG_WIFI_SSID is longer than 32 bytes");
_Static_assert(sizeof(CONFIG_WIFI_PASSWORD) <= STA_PASSWORD_FIELD_SIZE,
               "CONFIG_WIFI_PASSWORD is longer than 63 characters");

// cfg must be zero-initialised by the caller; only the bytes of the string
// are copied, so any unused tail of each field stays zero.
static void set_sta_credentials(wifi_config_t *cfg) {
    memcpy(cfg->sta.ssid, CONFIG_WIFI_SSID, sizeof(CONFIG_WIFI_SSID) - 1);
    memcpy(cfg->sta.password, CONFIG_WIFI_PASSWORD, sizeof(CONFIG_WIFI_PASSWORD));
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

// Set once we've learned the static address doesn't match this network; every
// later wake then skips apply_static_ip() and uses DHCP. Lives in RTC memory
// like the AP cache, so a power cycle wipes it and the next wake simply tries
// static again (costing at most one failed wake before it re-learns).
// No CRC: a corrupted flag only flips which mode the next wake tries first.
RTC_DATA_ATTR static bool rtc_static_ip_rejected;
// Set once DHCP has confirmed the static address is right, so a backend outage
// doesn't repeat the DHCP check on every wake.
RTC_DATA_ATTR static bool rtc_static_ip_verified;

static esp_netif_t *s_sta_netif;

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
    s_sta_netif = esp_netif_create_default_wifi_sta();
#ifdef CONFIG_STATIC_IP_ENABLE
    if (!rtc_static_ip_rejected) {
        apply_static_ip(s_sta_netif);
    } else {
        ESP_LOGI(TAG, "Static IP previously rejected, using DHCP");
    }
#endif

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
}

// Applies cfg, starts a connect attempt and waits for the result. A failed
// driver call returns false straight away instead of sitting out the timeout
// for an event that can never arrive.
static bool connect_with_config(wifi_config_t *cfg, uint32_t timeout_ms) {
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_set_config failed: %s", esp_err_to_name(err));
        return false;
    }

    err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_connect failed: %s", esp_err_to_name(err));
        return false;
    }

    EventBits_t bits = xEventGroupWaitBits(
        wifi_event_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
        pdTRUE,
        pdFALSE,
        pdMS_TO_TICKS(timeout_ms));

    return (bits & WIFI_CONNECTED_BIT) != 0;
}

// Cancels a connect attempt that is still in progress. The driver reports the
// abort with a DISCONNECTED event, which sets WIFI_FAIL_BIT asynchronously; if
// that stale bit were left behind, the next attempt's wait would return
// "failed" immediately. Waiting briefly for it (and clearing it) prevents that.
static void abort_pending_connect(void) {
    esp_err_t err = esp_wifi_disconnect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_disconnect returned %s", esp_err_to_name(err));
    }
    xEventGroupWaitBits(wifi_event_group, WIFI_FAIL_BIT, pdTRUE, pdFALSE, pdMS_TO_TICKS(100));
}

static bool try_fast_connect(void) {
    ESP_LOGI(TAG, "Attempting fast connect (channel%d)", rtc_wifi_cache.channel);

    wifi_config_t cfg = {0};
    set_sta_credentials(&cfg);
    cfg.sta.channel = rtc_wifi_cache.channel;
    memcpy(cfg.sta.bssid, rtc_wifi_cache.bssid, 6);
    cfg.sta.bssid_set = true;

    return connect_with_config(&cfg, 3000);
}

static bool try_full_scan_connect(void) {
    ESP_LOGI(TAG, "Falling back to full scan");

    wifi_config_t cfg = {0};
    set_sta_credentials(&cfg);
    cfg.sta.bssid_set = false;

    // A fast-connect attempt that timed out leaves the station mid-connect,
    // and esp_wifi_connect() would then be refused. Abort it first.
    abort_pending_connect();

    bool connected = connect_with_config(&cfg, 7000);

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

// Called by main.c when Wi-Fi associated but the backend couldn't be reached.
// With a static IP that is ambiguous: the address may be wrong for this
// network, or the backend may just be down. DHCP tells us which -- if the
// router's answer matches what we hard-coded, the static config was fine.
void wifi_report_backend_unreachable(void) {
#ifdef CONFIG_STATIC_IP_ENABLE
    // Already on DHCP, or already proved the static address matches the
    // router -- either way there is nothing new to learn, and skipping keeps a
    // backend outage from costing a DHCP exchange on every wake.
    if (rtc_static_ip_rejected || rtc_static_ip_verified) {
        return;
    }

    // The connect wait consumed the bit already; clearing again makes sure a
    // set bit below can only have come from the lease we are about to request.
    xEventGroupClearBits(wifi_event_group, WIFI_CONNECTED_BIT);

    esp_err_t err = esp_netif_dhcpc_start(s_sta_netif);
    if (err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STARTED) {
        ESP_LOGE(TAG, "Failed to start DHCP client: %s", esp_err_to_name(err));
        return;
    }

    EventBits_t bits = xEventGroupWaitBits(
        wifi_event_group,
        WIFI_CONNECTED_BIT,
        pdTRUE,
        pdFALSE,
        pdMS_TO_TICKS(5000));
    if (!(bits & WIFI_CONNECTED_BIT)) {
        // No lease means no evidence either way, so leave both flags alone.
        ESP_LOGW(TAG, "No DHCP lease within 5 s; cannot tell whether static IP is wrong");
        return;
    }

    esp_netif_ip_info_t leased;
    err = esp_netif_get_ip_info(s_sta_netif, &leased);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to read DHCP lease: %s", esp_err_to_name(err));
        return;
    }

    esp_ip4_addr_t static_ip;
    if (esp_netif_str_to_ip4(CONFIG_STATIC_IP_ADDR, &static_ip) != ESP_OK) {
        ESP_LOGE(TAG, "Static IP config has an invalid address string");
        return;
    }

    // Only the IP is compared: the backend sits on the same subnet, so a wrong
    // gateway or netmask can't be why this POST failed. A bad gateway shows up
    // later, where it's actually used (SNTP/DNS leaving the subnet).
    if (leased.ip.addr == static_ip.addr) {
        rtc_static_ip_verified = true;
        ESP_LOGI(TAG, "DHCP lease matches static config; static IP is fine, backend is the problem");
        return;
    }

    rtc_static_ip_rejected = true;
    ESP_LOGW(TAG, "Static IP %s does not match DHCP lease " IPSTR "; using DHCP from next wake",
             CONFIG_STATIC_IP_ADDR, IP2STR(&leased.ip));
#endif
}

// A fast connect can succeed against an AP that has moved (e.g. the router
// came back on another channel), but only the full-scan path rewrites the
// cache, so the stale channel would be reused -- and cost a slow scan -- on
// every later wake. Call this after a successful connect.
//
// No separate validity check: a garbage cache simply shows up as "differs"
// and gets overwritten with the real values.
static void refresh_cache_if_changed(void) {
    wifi_ap_record_t info;
    esp_err_t err = esp_wifi_sta_get_ap_info(&info);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_sta_get_ap_info failed: %s", esp_err_to_name(err));
        return;
    }

    if (info.primary != rtc_wifi_cache.channel ||
        memcmp(info.bssid, rtc_wifi_cache.bssid, sizeof(info.bssid)) != 0) {
        ESP_LOGI(TAG, "AP changed (channel %d -> %d); refreshing WiFi cache",
                 rtc_wifi_cache.channel, info.primary);
        cache_store(info.primary, info.bssid);
    }
}

bool wifi_connect_fast(void) {
    wifi_init_stack();

    rtc_wifi_boot_count++;
    ESP_LOGI(TAG, "Boot count: %lu", rtc_wifi_boot_count);

    if (cache_is_valid()) {
        if (try_fast_connect()) {
            refresh_cache_if_changed();
            return true;
        }
        ESP_LOGW(TAG, "Fast connect failed, falling back");
    } else {
        ESP_LOGI(TAG, "No valid WiFi cache, doing full scan");
    }

    return try_full_scan_connect();
}