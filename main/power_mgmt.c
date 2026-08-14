// power_mgmt.c
#include "power_mgmt.h"
#include "esp_log.h"
#include "esp_bit_defs.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdbool.h>
#include <stdint.h>

static const char *TAG = "power_mgmt";

// A stuck/faulty sensor is the only thing this timeout protects against.
// Waiting out a normal PIR hold time (up to ~30s) costs more charge awake
// at ~35mA than giving up early and paying for one spurious Wi-Fi
// reconnect+POST cycle (~80mA for ~1.5s), so the timeout is intentionally
// short rather than "as long as possible."
#define PIR_CLEAR_POLL_INTERVAL_MS 100
#define PIR_CLEAR_TIMEOUT_MS       3000

void power_mgmt_configure_wake_sources(void)
{
    gpio_set_direction(REED_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(REED_GPIO, GPIO_PULLDOWN_ONLY);

    gpio_set_direction(PIR_GPIO, GPIO_MODE_INPUT);

    uint64_t wake_pin_mask = (1ULL << PIR_GPIO) | (1ULL << REED_GPIO);

    esp_sleep_enable_ext1_wakeup_io(wake_pin_mask, ESP_EXT1_WAKEUP_ANY_HIGH);

    ESP_LOGI(TAG, "Wake sources armed: PIR=GPIO%d, REED=GPIO%d (ANY_HIGH)",
             PIR_GPIO, REED_GPIO);
}

wake_reason_t power_mgmt_get_wake_reason(void) {
    // esp_sleep_get_wakeup_causes() only means something if this boot
    // actually resumed from deep sleep. A power-on reset, brownout, or
    // external reset all land here too, and RTC memory (this cache
    // included) was just wiped in every one of those cases.
    if (esp_reset_reason() != ESP_RST_DEEPSLEEP) {
        return WAKE_REASON_BOOT;
    }

    uint32_t wakeup_causes = esp_sleep_get_wakeup_causes();

    if (!(wakeup_causes & BIT(ESP_SLEEP_WAKEUP_EXT1))) {
        return WAKE_REASON_UNKNOWN;
    }

    uint64_t wake_pins = esp_sleep_get_ext1_wakeup_status();
    bool pir_triggered  = wake_pins & (1ULL << PIR_GPIO);
    bool reed_triggered = wake_pins & (1ULL << REED_GPIO);

    if (pir_triggered && reed_triggered) {
        return WAKE_REASON_BOTH;
    } else if (pir_triggered) {
        return WAKE_REASON_PIR;
    } else if (reed_triggered) {
        return WAKE_REASON_REED;
    }

    return WAKE_REASON_UNKNOWN;
}

void power_mgmt_print_wake_reason(void)
{
    switch (power_mgmt_get_wake_reason()) {
        case WAKE_REASON_BOOT:
            ESP_LOGI(TAG, "Fresh boot (power-on/brownout/reset), not a sleep wake");
            ESP_LOGI(TAG, "Current PIR pin level:  %d", gpio_get_level(PIR_GPIO));
            ESP_LOGI(TAG, "Current REED pin level: %d", gpio_get_level(REED_GPIO));
            break;
        case WAKE_REASON_PIR:
            ESP_LOGI(TAG, "Woke from DEEP SLEEP — cause: PIR motion (GPIO%d)", PIR_GPIO);
            break;
        case WAKE_REASON_REED:
            ESP_LOGI(TAG, "Woke from DEEP SLEEP — cause: Reed switch (GPIO%d)", REED_GPIO);
            break;
        case WAKE_REASON_BOTH:
            ESP_LOGI(TAG, "Woke from DEEP SLEEP — cause: PIR + Reed simultaneously");
            break;
        case WAKE_REASON_UNKNOWN:
        default:
            ESP_LOGW(TAG, "Woke from DEEP SLEEP but wake pin unclear (wakeup_causes=0x%lx)",
                     (unsigned long)esp_sleep_get_wakeup_causes());
            break;
    }
}

void power_mgmt_wait_for_wake_pins_clear(void)
{
    uint32_t waited_ms = 0;

    while (waited_ms < PIR_CLEAR_TIMEOUT_MS) {
        bool pir_high  = gpio_get_level(PIR_GPIO);
        bool reed_high = gpio_get_level(REED_GPIO);

        if (!pir_high && !reed_high) {
            ESP_LOGI(TAG, "Wake pins clear after %lu ms", (unsigned long)waited_ms);
            return;
        }

        vTaskDelay(pdMS_TO_TICKS(PIR_CLEAR_POLL_INTERVAL_MS));
        waited_ms += PIR_CLEAR_POLL_INTERVAL_MS;
    }

    ESP_LOGW(TAG, "Wake pin(s) still high after %d ms timeout — sleeping anyway", PIR_CLEAR_TIMEOUT_MS);
}