#pragma once
#include "power_mgmt.h"
#include <stdbool.h>
#include <stdint.h>

// Fixed capacity: enough to ride out a multi-trigger intrusion with Wi-Fi
// down, small enough to keep NVS write traffic and RAM footprint modest.
#define EVENT_QUEUE_CAPACITY 8

typedef struct {
    uint32_t seq;
    bool seq_valid;
    wake_reason_t reason;
    bool time_valid;
    int64_t timestamp;
} queued_event_t;

// Appends one event to the durable NVS-backed queue. If the queue is
// already full, evicts the single oldest queued entry to make room --
// this device should always be able to record what's happening *now*,
// even at the cost of its oldest unread history.
//
// Call this before Wi-Fi comes up: the event must be durable before
// anything that can fail (the radio, the backend) gets involved.
void event_queue_push(uint32_t seq, bool seq_valid, wake_reason_t reason,
                       bool time_valid, int64_t timestamp);

// Number of events currently queued (0..EVENT_QUEUE_CAPACITY).
uint8_t event_queue_count(void);

// Copies up to max_out queued events, oldest first, into out_events.
// Returns how many were actually copied. Does not remove anything from
// the queue -- call event_queue_clear() only after delivery is confirmed.
uint8_t event_queue_peek_all(queued_event_t *out_events, uint8_t max_out);

// Finds the highest seq among queued events whose seq is trustworthy
// (seq_valid). Returns false if the queue is empty or holds only
// unreliable-seq placeholders, leaving *out_seq untouched.
//
// Needed after a power loss: queued events already own seq numbers the
// backend has never seen, so the backend's last_seq alone isn't a safe
// resume point.
bool event_queue_max_valid_seq(uint32_t *out_seq);

// Removes all currently queued events. Call only after a batch has been
// confirmed delivered -- calling it before that silently loses events.
void event_queue_clear(void);
