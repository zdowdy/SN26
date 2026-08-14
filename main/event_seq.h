#pragma once
#include <stdint.h>

// Increments the persisted sequence counter and returns the new value.
// Use on a normal sleep-wake.
uint32_t event_seq_next(void);

// Force-sets the persisted sequence counter to `from` and returns it.
// Use on a fresh boot (WAKE_REASON_BOOT), after asking the backend for
// its last known seq for this device — RTC memory was just wiped, so
// the counter can't be trusted to pick up where it left off on its own.
uint32_t event_seq_resume(uint32_t from);
