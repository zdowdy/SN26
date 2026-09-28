#include "event_seq.h"
#include "esp_attr.h"
#include "rtc_guard.h"

// seq and its trust flag live in one struct so a single CRC covers both --
// a bit flip that turns an untrusted counter "trusted" is exactly as
// dangerous as one that corrupts the number itself.
typedef struct {
    uint32_t seq;
    uint8_t trusted;       // 1 only if seq descends from a successful backend resume
    uint8_t reserved[3];   // explicit padding, always 0, so the CRC never reads indeterminate bytes
} seq_state_t;

// Zero-initialized on power-on: trusted=0, so an unknown state fails closed.
RTC_DATA_ATTR static seq_state_t s_state = {0};
RTC_DATA_ATTR static uint32_t s_state_crc = 0;

static void update_crc(void) {
    s_state_crc = rtc_guard_crc32(&s_state, sizeof(s_state));
}

bool event_seq_is_trusted(void) {
    return s_state_crc == rtc_guard_crc32(&s_state, sizeof(s_state)) &&
           s_state.trusted == 1;
}

uint32_t event_seq_next(void) {
    s_state.seq++;
    update_crc();
    return s_state.seq;
}

uint32_t event_seq_resume(uint32_t from) {
    s_state.seq = from;
    s_state.trusted = 1;
    update_crc();
    return s_state.seq;
}

uint32_t event_seq_mark_untrusted(void) {
    s_state.seq = 0;
    s_state.trusted = 0;
    update_crc();
    return s_state.seq;
}
