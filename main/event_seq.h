#pragma once
#include <stdint.h>
#include <stdbool.h>

// True if the persisted seq counter's CRC still matches. False means RTC
// memory was silently corrupted without a reset event; caller should
// treat this the same as a fresh-boot resume.
bool event_seq_is_valid(void);

// Increments the persisted sequence counter and returns the new value.
// Use on a normal sleep-wake.
uint32_t event_seq_next(void);

// Force-sets the persisted sequence counter to `from` and returns it.
// Use on a fresh boot (WAKE_REASON_BOOT), after asking the backend for
// its last known seq -- RTC memory was just wiped and can't be trusted.
uint32_t event_seq_resume(uint32_t from);
