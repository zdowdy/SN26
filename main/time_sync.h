#pragma once
#include <stdbool.h>
#include <stdint.h>

// Attempts a blocking SNTP sync. Call on WAKE_REASON_BOOT, or whenever
// time_sync_resync_due() says the last sync is too old to trust -- deep
// sleep's RTC timekeeping drifts and needs periodic correction. Updates
// the RTC-resident sync state and returns whether it's now trustworthy.
bool time_sync_perform(void);

// Whether the current system time can be trusted right now. False if
// time_sync_perform() has never succeeded this boot cycle, or if the
// stored sync state's CRC no longer matches.
bool time_sync_is_valid(void);

// Whether enough time has passed since the last successful sync that it
// should be redone. True if there's no valid prior sync at all.
bool time_sync_resync_due(void);

// Current time as Unix epoch seconds. Only meaningful when
// time_sync_is_valid() is true.
int64_t time_sync_get_unix_time(void);
