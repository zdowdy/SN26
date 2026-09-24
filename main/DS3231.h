#pragma once
#include "driver/i2c_master.h"
#include <time.h>

#define DS3231_I2C_ADDR 0x68

esp_err_t ds3231_init(i2c_master_bus_handle_t bus_handle, i2c_master_dev_handle_t *out_dev_handle);
esp_err_t ds3231_get_time(i2c_master_dev_handle_t dev_handle, struct tm *out_time);
esp_err_t ds3231_set_time(i2c_master_dev_handle_t dev_handle, const struct tm *time_set);