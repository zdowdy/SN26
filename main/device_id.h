#pragma once
#include <stddef.h>

// Hex-encoded MAC (12 chars)
#define DEVICE_ID_STRLEN 12

void device_id_get(char *out_buf, size_t buf_size);
