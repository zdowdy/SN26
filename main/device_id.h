#pragma once
#include <stddef.h>

// Hex-encoded MAC (12 chars), no separators, no null terminator counted.
#define DEVICE_ID_STRLEN 12

// Writes the device's stable ID (derived from the eFuse MAC) into out_buf
// as a null-terminated hex string. buf_size must be >= DEVICE_ID_STRLEN + 1.
void device_id_get(char *out_buf, size_t buf_size);
