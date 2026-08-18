#pragma once
#include "driver/gpio.h"
#include "esp_sleep.h"

#define PIR_GPIO   GPIO_NUM_27
#define REED_GPIO  GPIO_NUM_26

typedef enum {
    WAKE_REASON_UNKNOWN,
    WAKE_REASON_PIR,
    WAKE_REASON_REED,
    WAKE_REASON_BOTH,
    WAKE_REASON_BOOT,
    WAKE_REASON_RECHECK
} wake_reason_t;

void power_mgmt_configure_wake_sources(void);
void power_mgmt_print_wake_reason(void);
wake_reason_t power_mgmt_get_wake_reason(void);
void power_mgmt_wait_for_wake_pins_clear(void);