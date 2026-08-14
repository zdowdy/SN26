#include "event_seq.h"
#include "esp_attr.h"

RTC_DATA_ATTR static uint32_t s_seq = 0;

uint32_t event_seq_next(void) {
    s_seq++;
    return s_seq;
}

uint32_t event_seq_resume(uint32_t from) {
    s_seq = from;
    return s_seq;
}
