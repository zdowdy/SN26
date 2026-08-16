#include "event_seq.h"
#include "esp_attr.h"
#include "rtc_guard.h"

RTC_DATA_ATTR static uint32_t s_seq = 0;
RTC_DATA_ATTR static uint32_t s_seq_crc = 0;

static void update_crc(void) {
    s_seq_crc = rtc_guard_crc32(&s_seq, sizeof(s_seq));
}

bool event_seq_is_valid(void) {
    return s_seq_crc == rtc_guard_crc32(&s_seq, sizeof(s_seq));
}

uint32_t event_seq_next(void) {
    s_seq++;
    update_crc();
    return s_seq;
}

uint32_t event_seq_resume(uint32_t from) {
    s_seq = from;
    update_crc();
    return s_seq;
}
