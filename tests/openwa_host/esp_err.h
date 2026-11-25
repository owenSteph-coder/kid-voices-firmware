#pragma once
#include "../http_host/esp_err.h"
#define ESP_ERR_NOT_FOUND 0x105
const char *esp_err_to_name(esp_err_t error);
