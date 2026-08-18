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

// Guards against a stuck/faulty sensor. Waiting out a full PIR hold (~30s)
// costs more charge than giving up early and paying for one spurious
// reconnect+POST, so this timeout is intentionally short.
#define PIR_CLEAR_POLL_INTERVAL_MS 100
#define PIR_CLEAR_TIMEOUT_MS       3000

// EXT1 ANY_HIGH is level-triggered, so a pin still high at the timeout above
// gets excluded from the wake mask below instead of re-arming it -- otherwise
// it wakes again immediately. This interval is how often we recheck it.
#define RECHECK_INTERVAL_SEC 40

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
    // esp_sleep_get_wakeup_causes() only means something after a real
    // deep-sleep resume. Power-on/brownout/external resets land here too,
    // and RTC memory (including this cache) was just wiped in those cases.
    if (esp_reset_reason() != ESP_RST_DEEPSLEEP) {
        return WAKE_REASON_BOOT;
    }

    uint32_t wakeup_causes = esp_sleep_get_wakeup_causes();

    if (wakeup_causes & BIT(ESP_SLEEP_WAKEUP_EXT1)) {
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

    // A real EXT1 trigger takes priority above even if the recheck timer
    // also happened to be due -- only fall back to it once EXT1 is ruled out.
    if (wakeup_causes & BIT(ESP_SLEEP_WAKEUP_TIMER)) {
        return WAKE_REASON_RECHECK;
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
        case WAKE_REASON_RECHECK:
            ESP_LOGI(TAG, "Woke from DEEP SLEEP — cause: timer recheck of stuck wake pin");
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

    uint64_t stuck_mask = 0;
    if (gpio_get_level(PIR_GPIO))  stuck_mask |= (1ULL << PIR_GPIO);
    if (gpio_get_level(REED_GPIO)) stuck_mask |= (1ULL << REED_GPIO);

    // esp_sleep_enable_ext1_wakeup_io() only ever adds pins to the mask --
    // configure_wake_sources() already armed both pins this boot, so the
    // stuck one(s) must be explicitly removed, not "enabled" back in.
    uint64_t full_mask = (1ULL << PIR_GPIO) | (1ULL << REED_GPIO);
    if (stuck_mask == full_mask) {
        // Both pins stuck -- an empty EXT1 mask is invalid, so disable the
        // source entirely rather than leaving it armed with nothing in it.
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT1);
    } else {
        esp_sleep_disable_ext1_wakeup_io(stuck_mask);
    }
    esp_sleep_enable_timer_wakeup((uint64_t)RECHECK_INTERVAL_SEC * 1000000ULL);

    ESP_LOGW(TAG, "Wake pin(s) still high after %d ms — excluded from wake mask, "
                  "rechecking in %ds", PIR_CLEAR_TIMEOUT_MS, RECHECK_INTERVAL_SEC);
}