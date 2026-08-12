#include "driver/gpio.h"
#include "power_mgmt.h"
#include "nvs_flash.h"
#include "wifi_init.h"
#include "http_client.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

//#define PIR_GPIO 27
#define LED_GPIO 5
//#define REED_GPIO 26
#define DEBOUNCE_MS 50

//static QueueHandle_t gpio_evt_queue = NULL;
static const char *TAG = "app_main";

void app_main(void) {
    //gpio_set_direction(PIR_GPIO, GPIO_MODE_INPUT);
    //gpio_set_direction(LED_GPIO, GPIO_MODE_OUTPUT);
    //gpio_set_direction(REED_GPIO, GPIO_MODE_INPUT);
    //gpio_set_pull_mode(REED_GPIO, GPIO_PULLUP_ONLY);

    //configure_gpio_interrupts();
    //xTaskCreate(gpio_task, "gpio_task", 2048, NULL, 10, NULL);
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    power_mgmt_configure_wake_sources();
    wake_reason_t reason = power_mgmt_get_wake_reason();
    power_mgmt_print_wake_reason();
    
    bool connected = wifi_connect_fast();
    ESP_LOGI(TAG, "WIFI connect result: %d", connected);

    if (connected) {
        http_post_event(reason);
    }

    esp_err_t disc_err = esp_wifi_disconnect();
    if (disc_err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_disconnect() returned %s", esp_err_to_name(disc_err));
    }

    esp_err_t stop_err = esp_wifi_stop();
    if (stop_err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_stop() returned %s", esp_err_to_name(stop_err));
    }

    ESP_LOGI("app_main", "Sleeping in 5 seconds — trigger a sensor after that.");
    vTaskDelay(pdMS_TO_TICKS(5000));

    esp_deep_sleep_start();
}