#include "i2c_bus.h"
#include "esp_log.h"

static const char *TAG = "i2c_bus";

esp_err_t i2c_bus_init(i2c_master_bus_handle_t *out_bus_handle)
{
    i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_BUS_PORT,
        .sda_io_num = I2C_BUS_SDA_GPIO,
        .scl_io_num = I2C_BUS_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    return i2c_new_master_bus(&bus_config, out_bus_handle);
}

void i2c_bus_scan(i2c_master_bus_handle_t bus_handle)
{
    ESP_LOGI(TAG, "Scanning I2C bus...");
    int found = 0;

    // 0x00-0x07 and 0x78-0x7F are reserved by the I2C spec for bus-level
    // operations (general call, 10-bit addressing, high-speed mode setup),
    // not for slave devices, so there's nothing to probe there.
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        esp_err_t err = i2c_master_probe(bus_handle, addr, 50);

        if (err == ESP_OK) {
            ESP_LOGI(TAG, "  Found device at 0x%02X", addr);
            found++;
        } else if (err == ESP_ERR_TIMEOUT) {
            // Not a NACK -- the bus itself didn't respond at all, which
            // almost always means the pull-ups/wiring aren't right rather
            // than "no device at this address".
            ESP_LOGW(TAG, "  Timeout at 0x%02X -- check wiring/pull-ups", addr);
        }
    }

    ESP_LOGI(TAG, "Scan complete: %d device(s) found", found);
}
