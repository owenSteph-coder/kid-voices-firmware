#pragma once
#include "esp_err.h"
#include <stdbool.h>
typedef void *esp_http_client_handle_t;
typedef enum { HTTP_METHOD_GET,HTTP_METHOD_POST } esp_http_client_method_t;
enum { HTTP_TRANSPORT_OVER_TCP };
enum { HTTP_EVENT_ON_HEADER,HTTP_EVENT_ON_DATA };
typedef struct { int event_id; void *user_data; char *header_key,*header_value,*data; int data_len; } esp_http_client_event_t;
typedef struct {
    const char *url; int timeout_ms; bool disable_auto_redirect;
    int max_authorization_retries,buffer_size,buffer_size_tx;
    esp_err_t (*event_handler)(esp_http_client_event_t *);
    void *user_data; int transport_type;
} esp_http_client_config_t;
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *);
esp_err_t esp_http_client_set_method(esp_http_client_handle_t,esp_http_client_method_t);
esp_err_t esp_http_client_set_header(esp_http_client_handle_t,const char *,const char *);
esp_err_t esp_http_client_set_post_field(esp_http_client_handle_t,const char *,int);
esp_err_t esp_http_client_perform(esp_http_client_handle_t);
int esp_http_client_get_status_code(esp_http_client_handle_t);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t);
