#ifndef HTTP_CLIENT_H
#define HTTP_CLIENT_H

#include "esp_err.h"
#include "power_mgmt.h"

esp_err_t http_post_event(wake_reason_t reason);

#endif