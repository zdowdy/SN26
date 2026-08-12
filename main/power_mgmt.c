// power_mgmt.c
#include "power_mgmt.h"
#include "esp_log.h"
#include <stdbool.h>

static const char *TAG = "power_mgmt";

void power_mgmt_configure_wake_sources(void)
{
    gpio_set_direction(REED_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(REED_GPIO, GPIO_PULLDOWN_ONLY);

    gpio_set_direction(PIR_GPIO, GPIO_MODE_INPUT);

    uint64_t wake_pin_mask = (1ULL << PIR_GPIO) | (1ULL << REED_GPIO);

    esp_sleep_enable_ext1_wakeup(wake_pin_mask, ESP_EXT1_WAKEUP_ANY_HIGH);

    ESP_LOGI(TAG, "Wake sources armed: PIR=GPIO%d, REED=GPIO%d (ANY_HIGH)",
             PIR_GPIO, REED_GPIO);
}

void power_mgmt_print_wake_reason(void)
{
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();

    if (cause == ESP_SLEEP_WAKEUP_EXT1) {
        uint64_t wake_pins = esp_sleep_get_ext1_wakeup_status();

        bool pir_triggered  = wake_pins & (1ULL << PIR_GPIO);
        bool reed_triggered = wake_pins & (1ULL << REED_GPIO);

        if (pir_triggered) {
            ESP_LOGI(TAG, "Woke from DEEP SLEEP — cause: PIR motion (GPIO%d)", PIR_GPIO);
        }
        if (reed_triggered) {
            ESP_LOGI(TAG, "Woke from DEEP SLEEP — cause: Reed switch (GPIO%d)", REED_GPIO);
        }
        if (!pir_triggered && !reed_triggered) {
            ESP_LOGI(TAG, "Woke from DEEP SLEEP — cause: unknown pin in mask 0x%llx", wake_pins);
        }
    } else {
        ESP_LOGI(TAG, "Fresh boot (not a sleep wake). Reason code: %d", cause);
        ESP_LOGI(TAG, "Current PIR pin level:  %d", gpio_get_level(PIR_GPIO));
        ESP_LOGI(TAG, "Current REED pin level: %d", gpio_get_level(REED_GPIO));
    }
}

wake_reason_t power_mgmt_get_wake_reason(void) {
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();

    if (cause != ESP_SLEEP_WAKEUP_EXT1) {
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