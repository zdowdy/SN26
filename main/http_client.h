#ifndef HTTP_CLIENT_H
#define HTTP_CLIENT_H

#include "esp_err.h"
#include "event_queue.h"
#include "power_mgmt.h"
#include <stdbool.h>
#include <stdint.h>

// Posts every event in `events` (oldest first) as a single batch to
// /events/batch, reporting backlog_depth so the server knows how far
// behind this device had fallen. Returns ESP_OK only on a 2xx response --
// the caller should keep the queue intact on any other outcome.
esp_err_t http_post_events_batch(const char *device_id, const queued_event_t *events,
                                  uint8_t count, uint8_t backlog_depth);

// Asks the backend for the last seq on file for device_id, retrying a few
// times on transient failure. On success writes the answer into *out_seq
// and returns true; on failure returns false and leaves *out_seq untouched.
bool http_get_last_seq(const char *device_id, int32_t *out_seq);

#endif
