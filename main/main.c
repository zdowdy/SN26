#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define PIR_GPIO 27
#define LED_GPIO 5
#define REED_GPIO 26
#define DEBOUNCE_MS 50

void app_main(void) {
    gpio_set_direction(PIR_GPIO, GPIO_MODE_INPUT);
    gpio_set_direction(LED_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_direction(REED_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(REED_GPIO, GPIO_PULLUP_ONLY);

    int reed_stable_state = gpio_get_level(REED_GPIO);
    int reed_last_reading = reed_stable_state;
    TickType_t reed_last_change_tick = xTaskGetTickCount();

    while (1) {
        int motion = gpio_get_level(PIR_GPIO);
        gpio_set_level(LED_GPIO, motion);
        ESP_LOGI("PIR", "motion=%d", motion);

        int reed_reading = gpio_get_level(REED_GPIO);
        TickType_t now = xTaskGetTickCount();

        if (reed_reading != reed_last_reading) {
            reed_last_change_tick = now;
            reed_last_reading = reed_reading;
        }

        if ((now - reed_last_change_tick) >= pdMS_TO_TICKS(DEBOUNCE_MS)) {
            if (reed_reading != reed_stable_state) {
                reed_stable_state = reed_reading;
                ESP_LOGI("REED", "door_open=%d (confirmed)", reed_stable_state);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}