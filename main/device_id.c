#include "device_id.h"
#include "esp_mac.h"
#include <stdint.h>
#include <stdio.h>

void device_id_get(char *out_buf, size_t buf_size) {
    uint8_t mac[6];
    esp_efuse_mac_get_default(mac);
    snprintf(out_buf, buf_size, "%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}
