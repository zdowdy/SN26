#pragma once
#include <stdbool.h>
#include <stdint.h>

// Attempts an SNTP time sync (blocking, with a timeout). Call only on
// WAKE_REASON_BOOT -- on a normal sleep-wake the system clock already
// carries correct time forward across deep sleep on its own.
// Updates the RTC-resident "is time trustworthy" flag and returns its
// new value.
bool time_sync_perform(void);

// Whether the current system time can be trusted right now. False until
// a WAKE_REASON_BOOT wake successfully completes time_sync_perform();
// stays false across sleep (no retry) until the next fresh boot gives
// it another chance.
bool time_sync_is_valid(void);

// Current time as Unix epoch seconds. Only meaningful when
// time_sync_is_valid() is true.
int64_t time_sync_get_unix_time(void);
