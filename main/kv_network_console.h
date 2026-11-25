#pragma once
#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
bool kv_network_console_hidden(const char *prompt,char *out,size_t capacity);
esp_err_t kv_network_console_register(void);
