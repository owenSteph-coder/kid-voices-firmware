#pragma once
static inline void kv_host_log(const char *tag,const char *format,...) { (void)tag; (void)format; }
#define ESP_LOGI(...) kv_host_log(__VA_ARGS__)
#define ESP_LOGW(...) kv_host_log(__VA_ARGS__)
#define ESP_LOGE(...) kv_host_log(__VA_ARGS__)
