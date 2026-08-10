// power_mgmt.h
#pragma once
#include "driver/gpio.h"
#include "esp_sleep.h"

#define PIR_GPIO   GPIO_NUM_27
#define REED_GPIO  GPIO_NUM_26

void power_mgmt_configure_wake_sources(void);
void power_mgmt_print_wake_reason(void);