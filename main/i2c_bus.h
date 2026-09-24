#pragma once
#include "driver/i2c_master.h"

#define I2C_BUS_PORT     I2C_NUM_0
#define I2C_BUS_SDA_GPIO GPIO_NUM_21
#define I2C_BUS_SCL_GPIO GPIO_NUM_22

// Brings up the shared I2C master bus (SDA/SCL above) that every I2C
// peripheral on this board -- currently just the DS3231 -- attaches to.
// Call once, before any device is added to the bus.
esp_err_t i2c_bus_init(i2c_master_bus_handle_t *out_bus_handle);

// Diagnostic only: probes every valid 7-bit address and logs which ones
// ACK. Used to confirm wiring/power before writing device-specific driver
// code -- not part of the node's normal runtime behavior.
void i2c_bus_scan(i2c_master_bus_handle_t bus_handle);
