#pragma once
#include "esp_err.h"
#include "kv_net_policy.h"
/* Owned exclusively by network task. Never erases NVS on initialization error. */
esp_err_t kv_device_config_load(kv_net_config_t *config,char device_id[16]);
esp_err_t kv_device_config_save(const kv_net_config_t *config);
