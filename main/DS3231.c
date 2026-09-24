#include "DS3231.h"
#include "esp_log.h"

//BCD to DEC converter
static uint8_t bcd_to_dec(uint8_t bcd) {
    uint8_t ones = bcd & 0x0F;
    uint8_t tens = (bcd & 0xF0) >> 4;
    return ((tens * 10) + (ones));
}

//DEC to BCD converter
static uint8_t dec_to_bcd(uint8_t dec) {
    uint8_t tens = dec / 10;
    uint8_t ones = dec % 10;
    return ((tens << 4) | ones);
}

esp_err_t ds3231_init(i2c_master_bus_handle_t bus_handle, i2c_master_dev_handle_t *out_dev_handle) {
    i2c_device_config_t dev_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = DS3231_I2C_ADDR,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(bus_handle, &dev_config, out_dev_handle);
}

esp_err_t ds3231_get_time(i2c_master_dev_handle_t dev_handle, struct tm *out_time) {
    uint8_t reg_addr = 0x00;
    uint8_t raw_regs[7];
    esp_err_t err = i2c_master_transmit_receive(dev_handle, &reg_addr, 1, raw_regs, 7, 100);
    
    if (err != ESP_OK) {
        return err;
    }

    out_time->tm_sec = bcd_to_dec(raw_regs[0]);
    out_time->tm_min = bcd_to_dec(raw_regs[1]);
    out_time->tm_hour = bcd_to_dec(raw_regs[2] & 0x3F);
    out_time->tm_mday = bcd_to_dec(raw_regs[4]);
    out_time->tm_mon = bcd_to_dec(raw_regs[5] & 0x1F) - 1;
    out_time->tm_year = bcd_to_dec(raw_regs[6]) + 100;
    out_time->tm_isdst = 0;

    return ESP_OK;
}

esp_err_t ds3231_set_time(i2c_master_dev_handle_t dev_handle, const struct tm *time_set) {
    uint8_t write_buf[8];
    write_buf[0]=0;
    write_buf[1] = dec_to_bcd(time_set->tm_sec);
    write_buf[2] = dec_to_bcd(time_set->tm_min);
    write_buf[3] = dec_to_bcd(time_set->tm_hour);
    write_buf[4] = 1;
    write_buf[5] = dec_to_bcd(time_set->tm_mday);
    write_buf[6] = dec_to_bcd(time_set->tm_mon + 1);
    write_buf[7] = dec_to_bcd(time_set->tm_year - 100);
    
    return i2c_master_transmit(dev_handle, write_buf, sizeof(write_buf), 100);
}
