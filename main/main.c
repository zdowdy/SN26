#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define PIR_GPIO 27
#define LED_GPIO 5
#define REED_GPIO 26

void app_main(void) {
    gpio_set_direction(PIR_GPIO, GPIO_MODE_INPUT);
    gpio_set_direction(LED_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_direction(REED_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(REED_GPIO, GPIO_PULLUP_ONLY);

    while (1) {
        int motion = gpio_get_level(PIR_GPIO);
        int door_open = gpio_get_level(REED_GPIO);

        gpio_set_level(LED_GPIO, motion);
        ESP_LOGI("PIR", "motion=%d", motion);
        ESP_LOGI("REED", "door_open=%d", door_open);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}