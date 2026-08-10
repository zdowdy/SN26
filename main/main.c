#include "driver/gpio.h"
#include "power_mgmt.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

//#define PIR_GPIO 27
#define LED_GPIO 5
//#define REED_GPIO 26
#define DEBOUNCE_MS 50

//static QueueHandle_t gpio_evt_queue = NULL;
//static const char *TAG = "GPIO";

void app_main(void) {
    //gpio_set_direction(PIR_GPIO, GPIO_MODE_INPUT);
    //gpio_set_direction(LED_GPIO, GPIO_MODE_OUTPUT);
    //gpio_set_direction(REED_GPIO, GPIO_MODE_INPUT);
    //gpio_set_pull_mode(REED_GPIO, GPIO_PULLUP_ONLY);

    //configure_gpio_interrupts();
    //xTaskCreate(gpio_task, "gpio_task", 2048, NULL, 10, NULL);

    power_mgmt_configure_wake_sources();
    power_mgmt_print_wake_reason();

    ESP_LOGI("app_main", "Sleeping in 5 seconds — trigger a sensor after that.");
    vTaskDelay(pdMS_TO_TICKS(5000));

    esp_deep_sleep_start();
}