#include "rtc_guard.h"
#include "esp_rom_crc.h"

uint32_t rtc_guard_crc32(const void *data, size_t len) {
    return esp_rom_crc32_le(0, (const uint8_t *)data, (uint32_t)len);
}
