#ifndef HTTP_CLIENT_H
#define HTTP_CLIENT_H

#include "esp_err.h"
#include "power_mgmt.h"
#include <stdbool.h>
#include <stdint.h>

// seq_valid mirrors time_valid: false means seq is a last-resort placeholder
// (no trustworthy resume point was found) that the backend should log but
// not use for dedup/ordering.
esp_err_t http_post_event(wake_reason_t reason, const char *device_id, uint32_t seq,
                           bool seq_valid, bool time_valid, int64_t timestamp);

// Asks the backend for the last seq on file for device_id, retrying a few
// times on transient failure. On success writes the answer into *out_seq
// and returns true; on failure returns false and leaves *out_seq untouched.
bool http_get_last_seq(const char *device_id, int32_t *out_seq);

#endif
