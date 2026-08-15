#ifndef HTTP_CLIENT_H
#define HTTP_CLIENT_H

#include "esp_err.h"
#include "power_mgmt.h"
#include <stdbool.h>
#include <stdint.h>

esp_err_t http_post_event(wake_reason_t reason, const char *device_id, uint32_t seq,
                           bool time_valid, int64_t timestamp);

// Asks the backend for the last seq it has on file for device_id.
// Returns -1 if the device is unknown to the backend, or if the
// request fails for any reason (caller should treat both the same way).
int32_t http_get_last_seq(const char *device_id);

#endif
