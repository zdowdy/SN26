#pragma once
#include <stdbool.h>
#include <stdint.h>

// Attempts a blocking SNTP sync. Call only on WAKE_REASON_BOOT -- a normal
// sleep-wake keeps correct time across deep sleep on its own. Updates the
// RTC-resident "is time trustworthy" flag and returns its new value.
bool time_sync_perform(void);

// Whether the current system time can be trusted right now. False if a
// WAKE_REASON_BOOT wake hasn't yet completed time_sync_perform()
// successfully, or if the stored sync flag's CRC no longer matches.
bool time_sync_is_valid(void);

// Current time as Unix epoch seconds. Only meaningful when
// time_sync_is_valid() is true.
int64_t time_sync_get_unix_time(void);
