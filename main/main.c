#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#define PIR_GPIO 27
#define LED_GPIO 5
#define REED_GPIO 26
#define DEBOUNCE_MS 50

static QueueHandle_t gpio_evt_queue = NULL;
static const char *TAG = "GPIO";

static void IRAM_ATTR gpio_isr_handler(void *arg)
{
    uint32_t gpio_num = (uint32_t) arg;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    xQueueSendFromISR(gpio_evt_queue, &gpio_num, &xHigherPriorityTaskWoken);
    if (xHigherPriorityTaskWoken) {
        portYIELD_FROM_ISR();
    }
}

static void gpio_task(void *arg)
{
    static int reed_stable_state = -1;
    static int reed_last_reading = -1;
    static TickType_t reed_last_change_tick = 0;
    uint32_t gpio_num;
    
    for (;;) {
        if (xQueueReceive(gpio_evt_queue, &gpio_num, portMAX_DELAY)) {
            if (gpio_num == PIR_GPIO) {
                ESP_LOGI(TAG, "Motion detected");
            } else if (gpio_num == REED_GPIO) {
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
            }
        }
    }
}

static void configure_gpio_interrupts(void)
{
    gpio_config_t pir_conf = {
        .pin_bit_mask = (1ULL << PIR_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_POSEDGE
    };
    gpio_config(&pir_conf);

    gpio_config_t reed_conf = {
        .pin_bit_mask = (1ULL << REED_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE
    };
    gpio_config(&reed_conf);

    gpio_evt_queue = xQueueCreate(10, sizeof(uint32_t));

    gpio_install_isr_service(0);
    gpio_isr_handler_add(PIR_GPIO, gpio_isr_handler, (void*) PIR_GPIO);
    gpio_isr_handler_add(REED_GPIO, gpio_isr_handler, (void*) REED_GPIO);
}

void app_main(void) {
    gpio_set_direction(PIR_GPIO, GPIO_MODE_INPUT);
    gpio_set_direction(LED_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_direction(REED_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(REED_GPIO, GPIO_PULLUP_ONLY);

    configure_gpio_interrupts();
    xTaskCreate(gpio_task, "gpio_task", 2048, NULL, 10, NULL);
}