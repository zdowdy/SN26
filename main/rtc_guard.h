#pragma once
#include <stddef.h>
#include <stdint.h>

// CRC32 over an arbitrary block of memory. Used to detect silent
// RTC_DATA_ATTR corruption (e.g. voltage sag during retention) that a
// reset-reason check alone can't catch.
uint32_t rtc_guard_crc32(const void *data, size_t len);
